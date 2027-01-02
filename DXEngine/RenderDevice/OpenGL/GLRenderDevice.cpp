
#include "Precomp.h"
#include "GLRenderDevice.h"
#include "GLCachedTexture.h"
#include "GLFileResource.h"
#include "Utils/Logger.h"
#include "Packages/Engine/Resources/Level/UModel.h"
#include <dxwidgets/core/widget.h>
#include <cmath>
#include <cstring>

static Widget* InitGLWidget = nullptr;
extern "C"
{
	void* IntGetProcAddress(const GLubyte* name)
	{
		return reinterpret_cast<void*>(InitGLWidget->GetGLProcAddress((const char*)name));
	}
}

GLRenderDevice::GLRenderDevice(Widget* InViewport)
{
	Viewport = InViewport;
	if (!Init(Viewport->GetNativePixelWidth(), Viewport->GetNativePixelHeight(), false))
		Exception::Throw("Could not init GLRenderDevice" + (InitError.empty() ? std::string() : ": " + InitError));
}

GLRenderDevice::~GLRenderDevice()
{
	Exit();
}

int GLRenderDevice::GetSettingsMultisample()
{
	switch (AntialiasMode)
	{
	default:
	case 0: return 0;
	case 1: return 2;
	case 2: return 4;
	}
}

bool GLRenderDevice::Init(int NewX, int NewY, bool Fullscreen)
{
	// No window gives GL a float or HDR framebuffer, so the Hdr setting is
	// not taken here (the Vulkan device takes it from an scRGB swap chain):
	// the present pass's linear HDR curve into an 8-bit window kept the
	// mid-greys, pushed the darks down and whitened everything from 0.68 up
	ActiveHdr = false;
	BufferCount = UseVSync ? 2 : 3;

	try
	{
		Viewport->CreateGLContext();
		Viewport->MakeGLContextCurrent();

		InitGLWidget = Viewport;
		int result = ogl_LoadFunctions();
		InitGLWidget = nullptr;
		if (result == ogl_LOAD_FAILED)
			throw std::runtime_error("ogl_LoadFunctions failed");

		// The driver that draws: Mesa's llvmpipe and softpipe on the CPU
		const GLubyte* renderer = glGetString(GL_RENDERER);
		LogMessage(std::string("GLDrv: ") + (renderer ? (const char*)renderer : "no renderer named"));

		// Mesa's CPU driver, llvmpipe or softpipe, not asked for: no GPU here,
		// and the software device draws faster on the CPU (ENGINE.md, the
		// software device against Mesa's)
		if (!CPUDriver && renderer && (strstr((const char*)renderer, "llvmpipe") || strstr((const char*)renderer, "softpipe")))
			throw std::runtime_error(std::string("its driver draws on the CPU: ") + (const char*)renderer);

		// An ES context (RenderAPI::GLES) reports its version as
		// "OpenGL ES 3.2 <driver>"; the desktop one as "4.6 (Core Profile) ...".
		const GLubyte* version = glGetString(GL_VERSION);
		IsGLES = version && strncmp((const char*)version, "OpenGL ES", 9) == 0;
		if (IsGLES)
			LogMessage(std::string("GLDrv: OpenGL ES context, ") + (const char*)version);

		// What the driver has beyond its core: BC1
		// (EXT_texture_compression_s3tc, an extension to desktop GL's core as
		// to ES's), linear filtering of RGBA32F (OES_texture_float_linear;
		// desktop's core), anisotropy (EXT_texture_filter_anisotropic, ARB's,
		// or GL 4.6's core) and a clip distance (ES's EXT_clip_cull_distance;
		// desktop's own). Set at every start, so that a device made after
		// another keeps none of its; enumerated with glGetStringi, as the
		// loader does (ES 3.0 has no glGetString(GL_EXTENSIONS)). The GE8300
		// has no S3TC at all (BC1 textures decode to RGBA8 on the CPU) and
		// samples RGBA32F but cannot filter it (lightmaps and fog maps, which
		// would come up speckled): decoded on the CPU to RGBA8, the same
		// substitutions the Vulkan device makes for that GPU; a desktop driver
		// without S3TC decodes the same, and one without the anisotropy
		// extension (4.2 to 4.5) filters without it, where its samplers once
		// failed to be made.
		bool s3tc = false;
		bool floatLinear = !IsGLES;
		bool anisotropic = false;
		bool clipCullDistance = !IsGLES;
		int glMajor = 0, glMinor = 0;
		if (!IsGLES && version)
			sscanf((const char*)version, "%d.%d", &glMajor, &glMinor);
		else if (version)
			sscanf((const char*)version, "OpenGL ES %d.%d", &glMajor, &glMinor);
		const char* resetStatusName = nullptr;
		if (!IsGLES && (glMajor > 4 || (glMajor == 4 && glMinor >= 6)))
			anisotropic = true;
		GLint numExtensions = 0;
		glGetIntegerv(GL_NUM_EXTENSIONS, &numExtensions);
		for (GLint i = 0; i < numExtensions; i++)
		{
			const GLubyte* e = glGetStringi(GL_EXTENSIONS, (GLuint)i);
			if (e)
			{
				const char* name = (const char*)e;
				s3tc = s3tc || strcmp(name, "GL_EXT_texture_compression_s3tc") == 0 || strcmp(name, "GL_WEBGL_compressed_texture_s3tc") == 0;
				floatLinear = floatLinear || strcmp(name, "GL_OES_texture_float_linear") == 0;
				anisotropic = anisotropic || strcmp(name, "GL_EXT_texture_filter_anisotropic") == 0 || strcmp(name, "GL_ARB_texture_filter_anisotropic") == 0;
				clipCullDistance = clipCullDistance || strcmp(name, "GL_EXT_clip_cull_distance") == 0;
				if (strcmp(name, "GL_ARB_robustness") == 0)
					resetStatusName = "glGetGraphicsResetStatusARB";
				else if (strcmp(name, "GL_KHR_robustness") == 0 || (IsGLES && strcmp(name, "GL_EXT_robustness") == 0))
					resetStatusName = !IsGLES ? "glGetGraphicsResetStatus" : strcmp(name, "GL_KHR_robustness") == 0 ? "glGetGraphicsResetStatusKHR" : "glGetGraphicsResetStatusEXT";
			}
		}
		GLTextureUploader::SetS3TCSupported(s3tc);
		GLTextureUploader::SetRGBA32FLinearSupported(floatLinear);
		GLTextureUploader::SetBGRASupported(!IsGLES);
		SamplerAnisotropy = anisotropic;
		if (!s3tc)
			LogMessage("GLDrv: no S3TC; BC1 textures decoded on the CPU");
		if (!anisotropic)
			LogMessage("GLDrv: no anisotropic filtering");
		// A mirror's plane is clipped by a clip distance, which ES has only
		// with EXT_clip_cull_distance (Port Ex Machina's
		// tools/probes/probe-gles-scene.c asks a driver for it).
		ClipDistance = clipCullDistance;
		ClipDiscard = !clipCullDistance;
		if (!ClipDistance)
			LogMessage("GLDrv: EXT_clip_cull_distance absent; a mirror's plane is clipped by a discard");

		// A GPU reset reported where the window got a context lost on one
		// (GL 4.5's and ES 3.2's core, ARB_robustness, KHR_robustness,
		// ES's EXT_robustness), its status read at each frame's Lock; a
		// context of no reset notification reports none, and is not read
		// (bugs.md REN.80)
		GetResetStatus = nullptr;
		bool coreReset = IsGLES ? (glMajor > 3 || (glMajor == 3 && glMinor >= 2)) : (glMajor > 4 || (glMajor == 4 && glMinor >= 5));
		if (coreReset || resetStatusName)
		{
			GLint strategy = 0;
			glGetIntegerv(GL_RESET_NOTIFICATION_STRATEGY, &strategy);
			TakeGLErrors();
			if (strategy == GL_LOSE_CONTEXT_ON_RESET)
				GetResetStatus = coreReset ? glGetGraphicsResetStatus : (GLenum (CODEGEN_FUNCPTR*)(void))Viewport->GetGLProcAddress(resetStatusName);
		}
		LogMessage(GetResetStatus ? "GLDrv: the context reports a GPU reset, which ends the game" : "GLDrv: the context reports no GPU reset");

		// The largest scene the driver makes: its textures' side, its
		// framebuffers' (ES 3.1's and desktop 4.3's; a 4.2 driver answers
		// none) and its viewport's. A larger window is drawn smaller and
		// scaled up at the present (MaxRenderSize), where its scene buffers
		// failed to be made, the window black (bugs.md REN.76).
		{
			GLint textureSize = 0, framebufferWidth = 0, framebufferHeight = 0, viewportSize[2] = {};
			glGetIntegerv(GL_MAX_TEXTURE_SIZE, &textureSize);
			glGetIntegerv(GL_MAX_VIEWPORT_DIMS, viewportSize);
			glGetIntegerv(GL_MAX_FRAMEBUFFER_WIDTH, &framebufferWidth);
			glGetIntegerv(GL_MAX_FRAMEBUFFER_HEIGHT, &framebufferHeight);
			TakeGLErrors();
			MaxSceneSize = 0;
			for (GLint limit : { textureSize, viewportSize[0], viewportSize[1], framebufferWidth, framebufferHeight })
			{
				if (limit > 0)
					MaxSceneSize = MaxSceneSize > 0 ? std::min(MaxSceneSize, (int)limit) : (int)limit;
			}
		}

		// GL_MIRROR_CLAMP_TO_EDGE: 4.4 desktop and 3.2 ES core on paper, but
		// optional in practice (the GE8300's ES 3.2 driver rejects it: Port Ex
		// Machina's tools/probes/probe-gles-sampler.c). Probe once; fall back
		// to CLAMP_TO_EDGE where absent.
		{
			GLuint probe = 0;
			glGenSamplers(1, &probe);
			glSamplerParameteri(probe, GL_TEXTURE_WRAP_S, GL_MIRROR_CLAMP_TO_EDGE);
			SamplerMirrorClampEdge = glGetError() == GL_NO_ERROR;
			while (glGetError() != GL_NO_ERROR) {}
			glDeleteSamplers(1, &probe);
			if (!SamplerMirrorClampEdge)
				LogMessage("GLDrv: GL_MIRROR_CLAMP_TO_EDGE absent; clamping to edge");
		}

		CreateScenePass();
		CreatePresentPass();
		CreateBloomPass();

		Textures.reset(new GLTextureManager(this));
		Uploads.reset(new GLUploadManager(this));
	}
	catch (const std::exception& e)
	{
		LogMessage(std::string("Could not create opengl renderer: ") + e.what());
		InitError = e.what();
		Exit();
		return false;
	}

	if (!SetRes(NewX, NewY, Fullscreen))
	{
		Exit();
		return false;
	}

	// The first frame's scene buffers made within the start, as the D3D11
	// device makes its own, so that a driver that cannot make them gives way
	// to the software device with the reason logged (Engine::CreateGameWindow),
	// where the first frame's Lock skipped every frame after it, the window
	// black
	try
	{
		MakeSceneBuffers();
	}
	catch (const std::exception& e)
	{
		LogMessage(std::string("Could not create opengl renderer: could not make the scene buffers: ") + e.what());
		InitError = std::string("could not make the scene buffers: ") + e.what();
		Exit();
		return false;
	}

	return true;
}

bool GLRenderDevice::SetRes(int NewX, int NewY, bool Fullscreen)
{
	CurrentSizeX = NewX;
	CurrentSizeY = NewY;
	CurrentFullscreen = Fullscreen;

	BufferCount = UseVSync ? 2 : 3;

	Flush(1);
	return true;
}

void GLRenderDevice::Exit()
{
	if (Exited)
		return;
	Exited = true;

	LogMessage("GLDrv: exit called");

	// The engine closes the window -- and with it the GL context -- before
	// the device is destroyed, and a frame may still be queued when the game
	// ends (the intro level ends mid-frame): what is queued is let go, no
	// GL call made for it
	QueuedBatches.clear();
	SceneVertices = nullptr;
	SceneIndexes = nullptr;

	Uploads.reset();
	Textures.reset();
	ReleasePresentPass();
	ReleaseBloomPass();
	ReleaseScenePass();
	ReleaseSceneBuffers();
}

void GLRenderDevice::LogFrameGLErrors(const char* what)
{
	std::string errors = TakeGLErrors();
	if (errors.empty())
		return;
	// A lost context draws nothing again: the error, named, ends the game
	if (errors.find("GL_CONTEXT_LOST") != std::string::npos)
		throw std::runtime_error(std::string(what) + ": " + errors);
	std::string line = std::string("GLDrv: ") + what + ": " + errors;
	if (LoggedGLErrors.insert(line).second)
		LogMessage(line);
}

// The most samples a multisampled texture of the format takes, as the driver
// lists them for it (glGetInternalformativ, ES 3.1's and desktop 4.2's), the
// first of its list, and 1 where it lists none, the format taking no
// multisampling; GL_MAX_COLOR_TEXTURE_SAMPLES and
// GL_MAX_DEPTH_TEXTURE_SAMPLES, the most of any format, where it cannot say
static int FormatSamples(GLenum format)
{
	TakeGLErrors();
	GLint count = 0;
	glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, format, GL_NUM_SAMPLE_COUNTS, 1, &count);
	GLint most = 1;
	if (count > 0)
	{
		std::vector<GLint> samples(count);
		glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, format, GL_SAMPLES, count, samples.data());
		most = samples[0];
	}
	if (!TakeGLErrors().empty())
	{
		GLint maxColor = 0, maxDepth = 0;
		glGetIntegerv(GL_MAX_COLOR_TEXTURE_SAMPLES, &maxColor);
		glGetIntegerv(GL_MAX_DEPTH_TEXTURE_SAMPLES, &maxDepth);
		most = std::min(maxColor, maxDepth);
	}
	return most;
}

// Buffers the driver cannot make even at their fewest samples
// (ResizeSceneBuffers) are made at a lower render scale, step by step, where
// every frame was skipped, the window black; a GPU reset, or the least scale
// refused, throws: at the start the software device takes the device's
// place, in play the game ends (Lock)
void GLRenderDevice::MakeSceneBuffers()
{
	bool lowered = false;
	for (;;)
	{
		try
		{
			ResizeSceneBuffers(GetRenderWidth(), GetRenderHeight(), GetSettingsMultisample());
			break;
		}
		catch (const std::exception& e)
		{
			if ((GetResetStatus && GetResetStatus() != GL_NO_ERROR) || !LowerRenderScale("GLDrv", e.what()))
				throw;
			lowered = true;
		}
	}
	if (lowered)
		LogLoweredRenderScale("GLDrv");
}

void GLRenderDevice::ResizeSceneBuffers(int width, int height, int multisample)
{
	const int askedSamples = multisample;
	GLenum colorInternal = ActiveHdr ? GL_RGBA16F : SceneRGB10A2Failed ? GL_RGBA8 : GL_RGB10_A2;

	// The samples both attachments of the scene's framebuffer take, colour
	// and depth, each by its format's own list (FormatSamples), halved until
	// they fit, and never more than a storage or a framebuffer refused
	// (SceneSamplesCap). Found again only when the setting or the colour's
	// format changes: each ask makes a threaded driver finish its queue.
	if (multisample > 1)
	{
		if (SceneSamplesAsked != multisample || SceneSamplesFormat != colorInternal)
		{
			int most = std::min(FormatSamples(colorInternal), FormatSamples(GL_DEPTH_COMPONENT32F));
			int samples = multisample;
			while (samples > 1 && samples > most)
				samples /= 2;
			SceneSamplesAsked = multisample;
			SceneSamplesFormat = colorInternal;
			SceneSamplesFound = samples;
		}
		multisample = SceneSamplesFound;
		while (SceneSamplesCap > 0 && multisample > 1 && multisample > SceneSamplesCap)
			multisample /= 2;
	}
	multisample = std::max(multisample, 1);

	// The set is made when all of it is: a throw while a framebuffer or a
	// bloom level was being made left a half-made set that the next Lock at
	// the size took as whole, and Unlock or a read-back then dereferenced a
	// null
	if (SceneBuffers.Width == width && SceneBuffers.Height == height && multisample == SceneBuffers.Multisample &&
		SceneBuffers.ColorBuffer && SceneBuffers.DepthBuffer && SceneBuffers.PPImage[0] && SceneBuffers.PPImage[1] &&
		SceneBuffers.Framebuffer && SceneBuffers.PPFramebuffer[0] && SceneBuffers.PPFramebuffer[1] &&
		SceneBuffers.BlurLevels[SceneBuffers.NumBloomLevels - 1].HFramebuffer && SceneBuffers.BlurLevels[SceneBuffers.NumBloomLevels - 1].VFramebuffer)
		return;

	SceneBuffers.Framebuffer.reset();
	for (int i = 0; i < 2; i++)
	{
		SceneBuffers.PPFramebuffer[i].reset();
		SceneBuffers.PPImage[i].reset();
	}
	SceneBuffers.ColorBuffer.reset();
	SceneBuffers.DepthBuffer.reset();

	for (PPBlurLevel& level : SceneBuffers.BlurLevels)
	{
		level.VTexture.reset();
		level.VFramebuffer.reset();
		level.HTexture.reset();
		level.HFramebuffer.reset();
	}

	SceneBuffers.Width = width;
	SceneBuffers.Height = height;
	SceneBuffers.Multisample = multisample;

	// The scene and post-process color buffers are RGB10_A2: ten bits a
	// channel, so the darks band less than in D3DDrv's 8-bit frame, as in the
	// Vulkan device's A2B10G10R10 ones, at 8-bit's 32 bits a pixel, half a
	// float buffer's bandwidth, which tells most on a shared-memory SoC. The overbright the scene shader can write clamps at
	// the write, as in the original XOpenGLDrv's 8-bit buffer. Destination
	// alpha keeps 2 bits, and no blend reads it but into alpha. ES the same:
	// the Smart Pro's GE8300 draws, resolves, samples and reads RGB10_A2,
	// its ten bits kept (Port Ex Machina's tools/probes/probe-gles-scene.c).
	// Immutable storage takes the format alone: ES has no glTexImage2D of
	// RGB10_A2 from bytes.
	SceneBuffers.ColorFormat = colorInternal;

	// ES has no glTexImage2DMultisample: its glTexStorage2DMultisample (ES
	// 3.1) makes the same buffer, immutable, which a resize makes anew.
	auto multisampleImage = [&](GLenum internalFormat)
	{
		if (IsGLES)
			glTexStorage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, SceneBuffers.Multisample, internalFormat, SceneBuffers.Width, SceneBuffers.Height, GL_FALSE);
		else
			glTexImage2DMultisample(GL_TEXTURE_2D_MULTISAMPLE, SceneBuffers.Multisample, internalFormat, SceneBuffers.Width, SceneBuffers.Height, GL_FALSE);
	};

	// A multisampled storage the driver refuses: half the samples, and none
	// more from then on, where every Lock tried it again and skipped its frame
	auto samplesRefused = [&](const char* what) -> bool
	{
		std::string errors = TakeGLErrors();
		if (errors.empty())
			return false;
		LogMessage(std::string("GLDrv: ") + what + " refused at " + std::to_string(SceneBuffers.Multisample) + " samples (" + errors + "); " + std::to_string(SceneBuffers.Multisample / 2) + " in their place");
		SceneSamplesCap = SceneBuffers.Multisample / 2;
		SceneBuffers.ColorBuffer.reset();
		SceneBuffers.DepthBuffer.reset();
		ResizeSceneBuffers(width, height, askedSamples);
		return true;
	};

	SceneBuffers.ColorBuffer = std::make_shared<GLTexture2D>();
	if (SceneBuffers.Multisample > 1)
	{
		glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, SceneBuffers.ColorBuffer->Handle);
		SetDebugName(SceneBuffers.ColorBuffer, "SceneBuffers.ColorBuffer");
		multisampleImage(colorInternal);
		glTexParameteri(GL_TEXTURE_2D_MULTISAMPLE, GL_TEXTURE_MAX_LEVEL, 0);
		if (samplesRefused("glTexStorage2DMultisample(SceneBuffers.ColorBuffer)"))
			return;
	}
	else
	{
		glBindTexture(GL_TEXTURE_2D, SceneBuffers.ColorBuffer->Handle);
		SetDebugName(SceneBuffers.ColorBuffer, "SceneBuffers.ColorBuffer");
		glTexStorage2D(GL_TEXTURE_2D, 1, colorInternal, SceneBuffers.Width, SceneBuffers.Height);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
		ThrowIfGLError("glTexStorage2D(SceneBuffers.ColorBuffer) failed");
	}

	SceneBuffers.DepthBuffer = std::make_shared<GLTexture2D>();
	if (SceneBuffers.Multisample > 1)
	{
		glBindTexture(GL_TEXTURE_2D_MULTISAMPLE, SceneBuffers.DepthBuffer->Handle);
		SetDebugName(SceneBuffers.DepthBuffer, "SceneBuffers.DepthBuffer");
		multisampleImage(GL_DEPTH_COMPONENT32F);
		glTexParameteri(GL_TEXTURE_2D_MULTISAMPLE, GL_TEXTURE_MAX_LEVEL, 0);
		if (samplesRefused("glTexStorage2DMultisample(SceneBuffers.DepthBuffer)"))
			return;
	}
	else
	{
		glBindTexture(GL_TEXTURE_2D, SceneBuffers.DepthBuffer->Handle);
		SetDebugName(SceneBuffers.DepthBuffer, "SceneBuffers.DepthBuffer");
		glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, SceneBuffers.Width, SceneBuffers.Height, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
		ThrowIfGLError("glTexImage2D(SceneBuffers.DepthBuffer) failed");
	}

	for (int i = 0; i < 2; i++)
	{
		SceneBuffers.PPImage[i] = std::make_shared<GLTexture2D>();
		glBindTexture(GL_TEXTURE_2D, SceneBuffers.PPImage[i]->Handle);
		SetDebugName(SceneBuffers.PPImage[i], "SceneBuffers.PPImage");
		glTexStorage2D(GL_TEXTURE_2D, 1, colorInternal, SceneBuffers.Width, SceneBuffers.Height);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
		ThrowIfGLError("glTexStorage2D(SceneBuffers.PPImage) failed");
	}

	// Every framebuffer checked complete as it is made, the bound one: an
	// incomplete one surfaced later as "Lock failed", "Unlock failed" or
	// "ReadPixels failed" with no cause. The scene's, multisampled, gets half
	// its samples, from now on (checked before the post-process framebuffers
	// are made, which take one); a driver that cannot draw into RGB10_A2
	// (beside the depth, or alone) gets the 8-bit buffers, its samples found
	// again; any other incompleteness is the error, named.
	auto incomplete = [&](const char* what) -> bool
	{
		GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
		if (status == GL_FRAMEBUFFER_COMPLETE)
			return false;
		if (SceneBuffers.Multisample > 1 && !SceneBuffers.PPFramebuffer[0])
		{
			LogMessage(std::string("GLDrv: ") + what + " incomplete at " + std::to_string(SceneBuffers.Multisample) + " samples; " + std::to_string(SceneBuffers.Multisample / 2) + " in their place");
			SceneSamplesCap = SceneBuffers.Multisample / 2;
			SceneBuffers.ColorBuffer.reset();
			ResizeSceneBuffers(width, height, askedSamples);
			return true;
		}
		if (colorInternal == GL_RGB10_A2 && !SceneRGB10A2Failed)
		{
			LogMessage(std::string("GLDrv: ") + what + " incomplete with RGB10_A2; RGBA8 in its place");
			SceneRGB10A2Failed = true;
			SceneSamplesCap = 0;
			SceneBuffers.ColorBuffer.reset();
			ResizeSceneBuffers(width, height, askedSamples);
			return true;
		}
		throw std::runtime_error(std::string(what) + " incomplete, status " + std::to_string(status));
	};

	// Attached by glFramebufferTexture2D, a multisampled texture by its own
	// target, as ES 3.1 and desktop GL both take it: glFramebufferTexture is
	// ES 3.2's
	GLenum sceneTarget = SceneBuffers.Multisample > 1 ? GL_TEXTURE_2D_MULTISAMPLE : GL_TEXTURE_2D;
	SceneBuffers.Framebuffer = std::make_shared<GLFramebuffer>();
	glBindFramebuffer(GL_FRAMEBUFFER, SceneBuffers.Framebuffer->Handle);
	SetDebugName(SceneBuffers.Framebuffer, "SceneBuffers.Framebuffer");
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, sceneTarget, SceneBuffers.ColorBuffer->Handle, 0);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, sceneTarget, SceneBuffers.DepthBuffer->Handle, 0);
	ThrowIfGLError("Creating SceneBuffers.Framebuffer failed");
	if (incomplete("SceneBuffers.Framebuffer"))
		return;

	for (int i = 0; i < 2; i++)
	{
		SceneBuffers.PPFramebuffer[i] = std::make_shared<GLFramebuffer>();
		glBindFramebuffer(GL_FRAMEBUFFER, SceneBuffers.PPFramebuffer[i]->Handle);
		SetDebugName(SceneBuffers.PPFramebuffer[i], "SceneBuffers.PPFramebuffer");
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, SceneBuffers.PPImage[i]->Handle, 0);
		ThrowIfGLError("Creating SceneBuffers.PPFramebuffer failed");
		if (incomplete("SceneBuffers.PPFramebuffer"))
			return;
	}

	int bloomWidth = width;
	int bloomHeight = height;
	for (PPBlurLevel& level : SceneBuffers.BlurLevels)
	{
		bloomWidth = (bloomWidth + 1) / 2;
		bloomHeight = (bloomHeight + 1) / 2;

		level.VTexture = std::make_shared<GLTexture2D>();
		glBindTexture(GL_TEXTURE_2D, level.VTexture->Handle);
		SetDebugName(level.VTexture, "SceneBuffers.BlurLevels.VTexture");
		glTexStorage2D(GL_TEXTURE_2D, 1, colorInternal, bloomWidth, bloomHeight);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
		ThrowIfGLError("glTexStorage2D(SceneBuffers.BlurLevels.VTexture) failed");

		level.HTexture = std::make_shared<GLTexture2D>();
		glBindTexture(GL_TEXTURE_2D, level.HTexture->Handle);
		SetDebugName(level.HTexture, "SceneBuffers.BlurLevels.HTexture");
		glTexStorage2D(GL_TEXTURE_2D, 1, colorInternal, bloomWidth, bloomHeight);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
		ThrowIfGLError("glTexStorage2D(SceneBuffers.BlurLevels.HTexture) failed");

		level.VFramebuffer = std::make_shared<GLFramebuffer>();
		glBindFramebuffer(GL_FRAMEBUFFER, level.VFramebuffer->Handle);
		SetDebugName(level.VFramebuffer, "SceneBuffers.BlurLevels.VFramebuffer");
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, level.VTexture->Handle, 0);
		ThrowIfGLError("Creating SceneBuffers.BlurLevels.VFramebuffer failed");
		if (incomplete("SceneBuffers.BlurLevels.VFramebuffer"))
			return;

		level.HFramebuffer = std::make_shared<GLFramebuffer>();
		glBindFramebuffer(GL_FRAMEBUFFER, level.HFramebuffer->Handle);
		SetDebugName(level.HFramebuffer, "SceneBuffers.BlurLevels.HFramebuffer");
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, level.HTexture->Handle, 0);
		ThrowIfGLError("Creating SceneBuffers.BlurLevels.HFramebuffer failed");
		if (incomplete("SceneBuffers.BlurLevels.HFramebuffer"))
			return;

		level.Width = bloomWidth;
		level.Height = bloomHeight;
	}
}

// The scene's shaders and programs, GL ES's mip bias among their defines
void GLRenderDevice::CreateSceneShaders()
{
	std::vector<std::string> vertexDefines;
	if (ClipDistance)
		vertexDefines.push_back("CLIP_DISTANCE");
	ScenePass.VertexShader = CreateVertexShader("ScenePass.VertexShader", "shaders/Scene.vert", vertexDefines);
	std::vector<std::string> sceneDefines;
	if (!DarkClamp)
		sceneDefines.push_back("NO_DARKCLAMP");
	// GL ES's mip bias, which its samplers cannot take, in the scene's lookups
	// (Scene.frag), as desktop GL's samplers take it (CreateSceneSamplers;
	// bugs.md D.41)
	if (IsGLES && LODBias != 0.0f)
		sceneDefines.push_back("LOD_BIAS " + std::to_string(LODBias));
	if (MacroTwoPass)
		sceneDefines.push_back("MACRO_TWO_PASS");
	if (DetailBands)
		sceneDefines.push_back("DETAIL_BANDS");
	std::vector<std::string> alphaTestDefines = sceneDefines;
	alphaTestDefines.push_back("ALPHATEST");
	ScenePass.FragmentShader = CreateFragmentShader("ScenePass.PixelShader", "shaders/Scene.frag", sceneDefines);
	ScenePass.FragmentShaderAlphaTest = CreateFragmentShader("ScenePass.PixelShaderAlphaTest", "shaders/Scene.frag", alphaTestDefines);
	ScenePass.ShaderProgram = CreateProgram("ScenePass.ShaderProgram", ScenePass.VertexShader, ScenePass.FragmentShader);
	ScenePass.ShaderProgramAlphaTest = CreateProgram("ScenePass.ShaderProgramAlphaTest", ScenePass.VertexShader, ScenePass.FragmentShaderAlphaTest);

	// Without clip distances a mirror's frame is drawn by twins of the two
	// that discard what lies behind its plane, and no other draw pays for a
	// discard: one costs a tile-based GPU (PowerVR's) its removal of hidden
	// surfaces before shading.
	if (ClipDiscard)
	{
		std::vector<std::string> clipVertexDefines = { "CLIP_DISCARD" };
		std::vector<std::string> clipDefines = sceneDefines;
		clipDefines.push_back("CLIP_DISCARD");
		std::vector<std::string> clipAlphaTestDefines = alphaTestDefines;
		clipAlphaTestDefines.push_back("CLIP_DISCARD");
		ScenePass.ClipVertexShader = CreateVertexShader("ScenePass.ClipVertexShader", "shaders/Scene.vert", clipVertexDefines);
		ScenePass.ClipFragmentShader = CreateFragmentShader("ScenePass.ClipPixelShader", "shaders/Scene.frag", clipDefines);
		ScenePass.ClipFragmentShaderAlphaTest = CreateFragmentShader("ScenePass.ClipPixelShaderAlphaTest", "shaders/Scene.frag", clipAlphaTestDefines);
		ScenePass.ClipShaderProgram = CreateProgram("ScenePass.ClipShaderProgram", ScenePass.ClipVertexShader, ScenePass.ClipFragmentShader);
		ScenePass.ClipShaderProgramAlphaTest = CreateProgram("ScenePass.ClipShaderProgramAlphaTest", ScenePass.ClipVertexShader, ScenePass.ClipFragmentShaderAlphaTest);
	}
}

void GLRenderDevice::CreateScenePass()
{
	CreateSceneShaders();

	CreateSceneSamplers();

	for (int i = 0; i < 2; i++)
	{
		GLRasterizerDesc rasterizerDesc = {};
		rasterizerDesc.CullEnable = false;
		rasterizerDesc.FrontCounterClockwise = false;
		// Clipped at the near and far planes, as D3DDrv's depth under 0 and over
		// 1 is cut (dx-reverse-info d3ddrv-dll.md, the screen's pixels), as on ES
		rasterizerDesc.DepthClipEnable = true;
		rasterizerDesc.MultisampleEnable = i == 1;
		ScenePass.RasterizerState[i] = CreateRasterizerState(rasterizerDesc);
	}

	for (int i = 0; i < 33; i++)
	{
		GLBlendDesc blendDesc = {};
		blendDesc.RenderTarget[0].BlendEnable = true;
		if (i < 32)
		{
			switch (i & 3)
			{
			case 0: // PF_Translucent
				blendDesc.RenderTarget[0].BlendOp = GL_FUNC_ADD;
				blendDesc.RenderTarget[0].BlendOpAlpha = GL_FUNC_ADD;
				blendDesc.RenderTarget[0].SrcBlend = GL_ONE;
				blendDesc.RenderTarget[0].SrcBlendAlpha = GL_ONE;
				blendDesc.RenderTarget[0].DestBlend = GL_ONE_MINUS_SRC_COLOR;
				blendDesc.RenderTarget[0].DestBlendAlpha = GL_ONE_MINUS_SRC_ALPHA;
				break;
			case 1: // PF_Modulated
				blendDesc.RenderTarget[0].BlendOp = GL_FUNC_ADD;
				blendDesc.RenderTarget[0].BlendOpAlpha = GL_FUNC_ADD;
				blendDesc.RenderTarget[0].SrcBlend = GL_DST_COLOR;
				blendDesc.RenderTarget[0].SrcBlendAlpha = GL_DST_ALPHA;
				blendDesc.RenderTarget[0].DestBlend = GL_SRC_COLOR;
				blendDesc.RenderTarget[0].DestBlendAlpha = GL_SRC_ALPHA;
				break;
			case 2: // PF_Highlighted
				blendDesc.RenderTarget[0].BlendOp = GL_FUNC_ADD;
				blendDesc.RenderTarget[0].BlendOpAlpha = GL_FUNC_ADD;
				blendDesc.RenderTarget[0].SrcBlend = GL_ONE;
				blendDesc.RenderTarget[0].SrcBlendAlpha = GL_ONE;
				blendDesc.RenderTarget[0].DestBlend = GL_ONE_MINUS_SRC_ALPHA;
				blendDesc.RenderTarget[0].DestBlendAlpha = GL_ONE_MINUS_SRC_ALPHA;
				break;
			case 3: // Hmm, is it faster to keep the blend mode enabled or to toggle it?
				blendDesc.RenderTarget[0].BlendOp = GL_FUNC_ADD;
				blendDesc.RenderTarget[0].BlendOpAlpha = GL_FUNC_ADD;
				blendDesc.RenderTarget[0].SrcBlend = GL_ONE;
				blendDesc.RenderTarget[0].SrcBlendAlpha = GL_ONE;
				blendDesc.RenderTarget[0].DestBlend = GL_ZERO;
				blendDesc.RenderTarget[0].DestBlendAlpha = GL_ZERO;
				break;
			}
			if (i & 4) // PF_Invisible
				blendDesc.RenderTarget[0].RenderTargetWriteMask = false;
			else
				blendDesc.RenderTarget[0].RenderTargetWriteMask = true;
		}
		else // PF_SubpixelFont
		{
			blendDesc.RenderTarget[0].BlendOp = GL_FUNC_ADD;
			blendDesc.RenderTarget[0].BlendOpAlpha = GL_FUNC_ADD;
			blendDesc.RenderTarget[0].SrcBlend = GL_CONSTANT_COLOR;
			blendDesc.RenderTarget[0].SrcBlendAlpha = GL_CONSTANT_ALPHA;
			blendDesc.RenderTarget[0].DestBlend = GL_ONE_MINUS_SRC_COLOR;
			blendDesc.RenderTarget[0].DestBlendAlpha = GL_ONE_MINUS_SRC_ALPHA;
			blendDesc.RenderTarget[0].RenderTargetWriteMask = true;
		}
		ScenePass.Pipelines[i].BlendState = CreateBlendState(blendDesc);

		GLDepthStencilDesc depthStencilDesc = {};
		depthStencilDesc.DepthEnable = true;
		depthStencilDesc.DepthFunc = GL_LEQUAL;
		if (i & 8) // PF_Occlude
			depthStencilDesc.DepthWriteMask = true;
		else
			depthStencilDesc.DepthWriteMask = false;
		ScenePass.Pipelines[i].DepthStencilState = CreateDepthStencilState(depthStencilDesc);

		if ((i & 16) || i == 32) // PF_Masked or PF_SubpixelFont
			ScenePass.Pipelines[i].ShaderProgram = ScenePass.ShaderProgramAlphaTest.get();
		else
			ScenePass.Pipelines[i].ShaderProgram = ScenePass.ShaderProgram.get();

		ScenePass.Pipelines[i].PrimitiveTopology = GL_TRIANGLES;
	}
	for (int i = 0; i < 32; i++)
	{
		ScenePass.BiasedPipelines[i] = ScenePass.Pipelines[i];
		ScenePass.BiasedPipelines[i].DepthBias = -1.0f;
		ScenePass.AwayPipelines[i] = ScenePass.Pipelines[i];
		ScenePass.AwayPipelines[i].DepthBias = 1.0f;
	}

	// Line pipeline
	for (int i = 0; i < 2; i++)
	{
		GLBlendDesc blendDesc = {};
		blendDesc.RenderTarget[0].BlendEnable = true;
		blendDesc.RenderTarget[0].BlendOp = GL_FUNC_ADD;
		blendDesc.RenderTarget[0].BlendOpAlpha = GL_FUNC_ADD;
		blendDesc.RenderTarget[0].SrcBlend = GL_ONE;
		blendDesc.RenderTarget[0].SrcBlendAlpha = GL_ONE;
		blendDesc.RenderTarget[0].DestBlend = GL_ONE_MINUS_SRC_ALPHA;
		blendDesc.RenderTarget[0].DestBlendAlpha = GL_ONE_MINUS_SRC_ALPHA;
		blendDesc.RenderTarget[0].RenderTargetWriteMask = true;
		ScenePass.LinePipeline[i].BlendState = CreateBlendState(blendDesc);

		GLDepthStencilDesc depthStencilDesc = {};
		depthStencilDesc.DepthEnable = true;
		depthStencilDesc.DepthFunc = GL_LEQUAL;
		depthStencilDesc.DepthWriteMask = true;
		ScenePass.LinePipeline[i].DepthStencilState = CreateDepthStencilState(depthStencilDesc);

		ScenePass.LinePipeline[i].ShaderProgram = ScenePass.ShaderProgram.get();
		ScenePass.LinePipeline[i].PrimitiveTopology = GL_LINES;

		if (i == 0)
		{
			ScenePass.LinePipeline[i].MinDepth = 0.0f;
			ScenePass.LinePipeline[i].MaxDepth = 0.1f;
		}
	}

	ScenePass.VertexBuffer = CreateBuffer(GL_ARRAY_BUFFER, GL_STREAM_DRAW, nullptr, SceneVertexBufferSize * sizeof(GLSceneVertex), "ScenePass.VertexBuffer");
	ScenePass.IndexBuffer = CreateBuffer(GL_ELEMENT_ARRAY_BUFFER, GL_STREAM_DRAW, nullptr, SceneIndexBufferSize * sizeof(uint32_t), "ScenePass.IndexBuffer");
	ScenePass.ConstantBuffer = CreateBuffer(GL_UNIFORM_BUFFER, GL_STREAM_DRAW, nullptr, sizeof(GLScenePushConstants), "ScenePass.ConstantBuffer");
	// A node's constants begin where a range of the buffer may be bound
	GLint alignment = 1;
	glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &alignment);
	alignment = std::max(alignment, 1);
	ConstantStride = (sizeof(GLScenePushConstants) + (size_t)alignment - 1) / (size_t)alignment * (size_t)alignment;

	ScenePass.InputLayout = std::make_shared<GLInputLayout>();
	glBindVertexArray(ScenePass.InputLayout->Handle);
	SetDebugName(ScenePass.InputLayout, "ScenePass.InputLayout");
	glBindBuffer(GL_ARRAY_BUFFER, ScenePass.VertexBuffer->Handle);
	glEnableVertexAttribArray(0);
	glVertexAttribIPointer(0, 1, GL_UNSIGNED_INT, sizeof(GLSceneVertex), (const void*)offsetof(GLSceneVertex, Flags));
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(GLSceneVertex), (const void*)offsetof(GLSceneVertex, Position));
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(GLSceneVertex), (const void*)offsetof(GLSceneVertex, TexCoord));
	glEnableVertexAttribArray(3);
	glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(GLSceneVertex), (const void*)offsetof(GLSceneVertex, TexCoord2));
	glEnableVertexAttribArray(4);
	glVertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, sizeof(GLSceneVertex), (const void*)offsetof(GLSceneVertex, TexCoord3));
	glEnableVertexAttribArray(5);
	glVertexAttribPointer(5, 2, GL_FLOAT, GL_FALSE, sizeof(GLSceneVertex), (const void*)offsetof(GLSceneVertex, TexCoord4));
	glEnableVertexAttribArray(6);
	glVertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, sizeof(GLSceneVertex), (const void*)offsetof(GLSceneVertex, Color));
	glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void GLRenderDevice::CreateSceneSamplers()
{
	// Smoothed or not, wrapped or clamped.
	for (int i = 0; i < 4; i++)
	{
		ScenePass.Samplers[i] = std::make_shared<GLSampler>();
		glBindSampler(0, ScenePass.Samplers[i]->Handle); // We must bind it before it actually exists. So stupid!
		SetDebugName(ScenePass.Samplers[i], "ScenePass.Samplers");

		GLuint sampler = ScenePass.Samplers[i]->Handle;

		GLint addressmode = (i & 2) ? (SamplerMirrorClampEdge ? GL_MIRROR_CLAMP_TO_EDGE : GL_CLAMP_TO_EDGE) : GL_REPEAT;

#if 0
		glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, (i & 1) ? GL_NEAREST : GL_LINEAR);
		glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, (i & 1) ? GL_NEAREST : GL_LINEAR);
#else
		glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, (i & 1) ? GL_NEAREST_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_LINEAR);
		glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, (i & 1) ? GL_NEAREST : GL_LINEAR);
		// The smooth scene samplers, as the Vulkan device's, a NoSmooth
		// texture point-sampled as D3DDrv draws it (bugs.md D.40); needs
		// EXT_texture_filter_anisotropic
		if (SamplerAnisotropy && (i & 1) == 0)
			glSamplerParameterf(sampler, GL_TEXTURE_MAX_ANISOTROPY_EXT, 8.0f);
#endif
		glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, addressmode);
		glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, addressmode);
		glSamplerParameteri(sampler, GL_TEXTURE_WRAP_R, addressmode);
		if (!IsGLES)
		{
			// GL_TEXTURE_LOD_BIAS is desktop GL only (Mesa tolerates it, the
			// GE8300 rejects it); ES has no sampler LOD bias at all.
			glSamplerParameterf(sampler, GL_TEXTURE_LOD_BIAS, LODBias);
		}

		ThrowIfGLError("Could not create sampler");
	}
}

void GLRenderDevice::ReleaseSceneSamplers()
{
	for (auto& sampler : ScenePass.Samplers)
	{
		sampler.reset();
	}
}

void GLRenderDevice::ReleaseScenePass()
{
	ScenePass.VertexShader.reset();
	ScenePass.InputLayout.reset();
	ScenePass.VertexBuffer.reset();
	ScenePass.IndexBuffer.reset();
	ScenePass.ConstantBuffer.reset();
	ScenePass.RasterizerState[0].reset();
	ScenePass.RasterizerState[1].reset();
	ScenePass.ShaderProgram.reset();
	ScenePass.ShaderProgramAlphaTest.reset();
	ReleaseSceneSamplers();
	for (auto& pipeline : ScenePass.Pipelines)
	{
		pipeline.BlendState.reset();
		pipeline.DepthStencilState.reset();
	}
	for (auto& pipeline : ScenePass.BiasedPipelines)
	{
		pipeline.BlendState.reset();
		pipeline.DepthStencilState.reset();
	}
	for (auto& pipeline : ScenePass.AwayPipelines)
	{
		pipeline.BlendState.reset();
		pipeline.DepthStencilState.reset();
	}
	for (int i = 0; i < 2; i++)
	{
		ScenePass.LinePipeline[i].BlendState.reset();
		ScenePass.LinePipeline[i].DepthStencilState.reset();
	}
}

void GLRenderDevice::ReleaseBloomPass()
{
	BloomPass.Extract.reset();
	BloomPass.Combine.reset();
	BloomPass.BlurVertical.reset();
	BloomPass.BlurHorizontal.reset();
	BloomPass.ConstantBuffer.reset();
	BloomPass.AdditiveBlendState.reset();
}

void GLRenderDevice::ReleasePresentPass()
{
	PresentPass.PPStepLayout.reset();
	PresentPass.PPStep.reset();
	PresentPass.PPStepVertexBuffer.reset();
	for (auto& shader : PresentPass.Present) shader.reset();
	PresentPass.PresentConstantBuffer.reset();
	PresentPass.DitherTexture.reset();
	PresentPass.PPLinearClamp.reset();
	PresentPass.PPNearestRepeat.reset();
	PresentPass.BlendState.reset();
	PresentPass.DepthStencilState.reset();
	PresentPass.RasterizerState.reset();
}

void GLRenderDevice::ReleaseSceneBuffers()
{
	SceneBuffers.Framebuffer.reset();
	for (int i = 0; i < 2; i++)
	{
		SceneBuffers.PPFramebuffer[i].reset();
		SceneBuffers.PPImage[i].reset();
	}
	SceneBuffers.ColorBuffer.reset();
	SceneBuffers.DepthBuffer.reset();
	for (PPBlurLevel& level : SceneBuffers.BlurLevels)
	{
		level.VTexture.reset();
		level.VFramebuffer.reset();
		level.HTexture.reset();
		level.HFramebuffer.reset();
	}
}

GLRenderDevice::ScenePipelineState* GLRenderDevice::GetPipeline(uint32_t PolyFlags, int depthBias)
{
	int index;
	if (PolyFlags & PF_Translucent)
	{
		index = 0;
	}
	else if (PolyFlags & PF_Modulated)
	{
		index = 1;
	}
	else if (PolyFlags & PF_Highlighted)
	{
		index = 2;
	}
	else
	{
		index = 3;
	}

	if (PolyFlags & PF_Invisible)
	{
		index |= 4;
	}
	if (PolyFlags & PF_Occlude)
	{
		index |= 8;
	}
	if (PolyFlags & PF_Masked)
	{
		index |= 16;
	}

	if (PolyFlags == PF_SubpixelFont)
	{
		index = 32;
	}

	if (depthBias > 0 && index < 32)
		return &ScenePass.BiasedPipelines[index];
	if (depthBias < 0 && index < 32)
		return &ScenePass.AwayPipelines[index];
	return &ScenePass.Pipelines[index];
}

void GLRenderDevice::RunBloomPass()
{
	GLTexture2D* srvs[1] = {};

	float blurAmount = 0.6f + BloomAmount * (1.9f / 255.0f);
	GLBloomPushConstants pushconstants;
	ComputeBlurSamples(7, blurAmount, pushconstants.SampleWeights);

	SetBufferData(GL_UNIFORM_BUFFER, GL_STREAM_DRAW, BloomPass.ConstantBuffer.get(), &pushconstants, sizeof(GLBloomPushConstants));

	GLBuffer* cbs[1] = { BloomPass.ConstantBuffer.get() };
	GLSampler* samplers[1] = { PresentPass.PPLinearClamp.get() };
	glBindVertexArray(PresentPass.PPStepLayout->Handle);
	SetRasterizerState(PresentPass.RasterizerState.get());
	SetUniformBuffers(0, 1, cbs);
	SetSamplers(0, 1, samplers);
	SetDepthStencilState(PresentPass.DepthStencilState.get());
	SetBlendState(PresentPass.BlendState.get());

	GLViewport viewport = {};
	viewport.MaxDepth = 1.0f;

	// Extract overbright pixels that we want to bloom:
	viewport.Width = (float)SceneBuffers.BlurLevels[0].Width;
	viewport.Height = (float)SceneBuffers.BlurLevels[0].Height;

	srvs[0] = SceneBuffers.PPImage[0].get();
	glBindFramebuffer(GL_FRAMEBUFFER, SceneBuffers.BlurLevels[0].VFramebuffer->Handle);
	{ GLenum glAtt = GL_COLOR_ATTACHMENT0; glDrawBuffers(1, &glAtt); } // ES has only glDrawBuffers
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	glUseProgram(BloomPass.ExtractProgram->Handle);
	SetViewport(viewport);
	SetTextures(0, 1, srvs);
	glDrawArrays(GL_TRIANGLES, 0, 6);

	// Blur and downscale:
	for (int i = 0; i < SceneBuffers.NumBloomLevels - 1; i++)
	{
		auto& blevel = SceneBuffers.BlurLevels[i];
		auto& next = SceneBuffers.BlurLevels[i + 1];

		viewport.Width = (float)blevel.Width;
		viewport.Height = (float)blevel.Height;
		SetViewport(viewport);
		BlurStep(blevel.VTexture.get(), blevel.HFramebuffer.get(), false);
		BlurStep(blevel.HTexture.get(), blevel.VFramebuffer.get(), true);

		// Linear downscale:
		viewport.Width = (float)next.Width;
		viewport.Height = (float)next.Height;
		srvs[0] = blevel.VTexture.get();

		glBindFramebuffer(GL_FRAMEBUFFER, next.VFramebuffer->Handle);
		{ GLenum glAtt = GL_COLOR_ATTACHMENT0; glDrawBuffers(1, &glAtt); } // ES has only glDrawBuffers
		glReadBuffer(GL_COLOR_ATTACHMENT0);
		glUseProgram(BloomPass.CombineProgram->Handle);
		SetViewport(viewport);
		SetTextures(0, 1, srvs);
		glDrawArrays(GL_TRIANGLES, 0, 6);
	}

	// Blur and upscale:
	for (int i = SceneBuffers.NumBloomLevels - 1; i > 0; i--)
	{
		auto& blevel = SceneBuffers.BlurLevels[i];
		auto& next = SceneBuffers.BlurLevels[i - 1];

		viewport.Width = (float)blevel.Width;
		viewport.Height = (float)blevel.Height;
		SetViewport(viewport);
		BlurStep(blevel.VTexture.get(), blevel.HFramebuffer.get(), false);
		BlurStep(blevel.HTexture.get(), blevel.VFramebuffer.get(), true);

		// Linear upscale:
		viewport.Width = (float)next.Width;
		viewport.Height = (float)next.Height;
		srvs[0] = blevel.VTexture.get();
		glBindFramebuffer(GL_FRAMEBUFFER, next.VFramebuffer->Handle);
		{ GLenum glAtt = GL_COLOR_ATTACHMENT0; glDrawBuffers(1, &glAtt); } // ES has only glDrawBuffers
		glReadBuffer(GL_COLOR_ATTACHMENT0);
		glUseProgram(BloomPass.CombineProgram->Handle);
		SetViewport(viewport);
		SetTextures(0, 1, srvs);
		glDrawArrays(GL_TRIANGLES, 0, 6);
	}

	viewport.Width = (float)SceneBuffers.BlurLevels[0].Width;
	viewport.Height = (float)SceneBuffers.BlurLevels[0].Height;
	SetViewport(viewport);
	BlurStep(SceneBuffers.BlurLevels[0].VTexture.get(), SceneBuffers.BlurLevels[0].HFramebuffer.get(), false);
	BlurStep(SceneBuffers.BlurLevels[0].HTexture.get(), SceneBuffers.BlurLevels[0].VFramebuffer.get(), true);
}

// The world's frame copied out, its bloom taken into the levels and added
// into the scene, then the scene's framebuffer and state again, as Lock binds
// them, for the windows drawn over it:
// the windows drawn after it stay sharp, and the screen flash, the loading
// screen's dimming and the menus' masks, drawn over the world after it,
// cover its bloom as they cover the world (D3DDrv's EndFlash blends over all
// the frame, D3DDrv.dll 0x10007c90), where added at Unlock it lay over them
// whole
void GLRenderDevice::TakeBloom()
{
	if (!Bloom || !IsLocked)
		return;

	DrawBatches();
	SetClipDistance(false);
	ClipDiscardOn = false;
	// The draws after it too, until the next scene node
	QueuedNodes.back().ClipDistance = false;
	QueuedNodes.back().ClipDiscard = false;

	glBindFramebuffer(GL_READ_FRAMEBUFFER, SceneBuffers.Framebuffer->Handle);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, SceneBuffers.PPFramebuffer[0]->Handle);
	{ GLenum glAtt = GL_COLOR_ATTACHMENT0; glDrawBuffers(1, &glAtt); } // ES has only glDrawBuffers
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	glBlitFramebuffer(0, 0, SceneBuffers.Width, SceneBuffers.Height, 0, 0, SceneBuffers.Width, SceneBuffers.Height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	RunBloomPass();
	AddBloom(SceneBuffers.Framebuffer.get());

	glBindFramebuffer(GL_FRAMEBUFFER, SceneBuffers.Framebuffer->Handle);
	{ GLenum glAtt = GL_COLOR_ATTACHMENT0; glDrawBuffers(1, &glAtt); } // ES has only glDrawBuffers
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ScenePass.IndexBuffer->Handle);
	glBindVertexArray(ScenePass.InputLayout->Handle);
	GLBuffer* cbs[1] = { ScenePass.ConstantBuffer.get() };
	SetUniformBuffers(0, 1, cbs);
	SetRasterizerState(ScenePass.RasterizerState[SceneBuffers.Multisample > 1].get());
	ForgetDrawState(); // the next draw sets its node's viewport again
}

// The bloom RunBloomPass left in the first level, added into the target, the
// scene's framebuffer (TakeBloom)
void GLRenderDevice::AddBloom(GLFramebuffer* target)
{
	GLBuffer* cbs[1] = { BloomPass.ConstantBuffer.get() };
	GLSampler* samplers[1] = { PresentPass.PPLinearClamp.get() };
	glBindVertexArray(PresentPass.PPStepLayout->Handle);
	SetRasterizerState(PresentPass.RasterizerState.get());
	SetUniformBuffers(0, 1, cbs);
	SetSamplers(0, 1, samplers);
	SetDepthStencilState(PresentPass.DepthStencilState.get());

	GLViewport viewport = {};
	viewport.Width = (float)SceneBuffers.Width;
	viewport.Height = (float)SceneBuffers.Height;
	viewport.MaxDepth = 1.0f;
	GLTexture2D* srvs[1] = { SceneBuffers.BlurLevels[0].VTexture.get() };
	glBindFramebuffer(GL_FRAMEBUFFER, target->Handle);
	{ GLenum glAtt = GL_COLOR_ATTACHMENT0; glDrawBuffers(1, &glAtt); } // ES has only glDrawBuffers
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	glUseProgram(BloomPass.CombineProgram->Handle);
	SetBlendState(BloomPass.AdditiveBlendState.get());
	SetViewport(viewport);
	SetTextures(0, 1, srvs);
	glDrawArrays(GL_TRIANGLES, 0, 6);
}

void GLRenderDevice::BlurStep(GLTexture2D* input, GLFramebuffer* output, bool vertical)
{
	glBindFramebuffer(GL_FRAMEBUFFER, output->Handle);
	{ GLenum glAtt = GL_COLOR_ATTACHMENT0; glDrawBuffers(1, &glAtt); } // ES has only glDrawBuffers
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	glUseProgram(vertical ? BloomPass.BlurVerticalProgram->Handle : BloomPass.BlurHorizontalProgram->Handle);
	SetTextures(0, 1, &input);
	glDrawArrays(GL_TRIANGLES, 0, 6);
}

float GLRenderDevice::ComputeBlurGaussian(float n, float theta) // theta = Blur Amount
{
	return (float)((1.0f / std::sqrt(2 * 3.14159265359f * theta)) * std::exp(-(n * n) / (2.0f * theta * theta)));
}

void GLRenderDevice::ComputeBlurSamples(int sampleCount, float blurAmount, float* sampleWeights)
{
	sampleWeights[0] = ComputeBlurGaussian(0, blurAmount);

	float totalWeights = sampleWeights[0];

	for (int i = 0; i < sampleCount / 2; i++)
	{
		float weight = ComputeBlurGaussian(i + 1.0f, blurAmount);

		sampleWeights[i * 2 + 1] = weight;
		sampleWeights[i * 2 + 2] = weight;

		totalWeights += weight * 2;
	}

	for (int i = 0; i < sampleCount; i++)
	{
		sampleWeights[i] /= totalWeights;
	}
}

void GLRenderDevice::CreateBloomPass()
{
	BloomPass.Extract = CreateFragmentShader("BloomPass.Extract", "shaders/BloomExtract.frag");
	BloomPass.ExtractProgram = CreateProgram("BloomPass.ExtractProgram", PresentPass.PPStep, BloomPass.Extract);
	BloomPass.Combine = CreateFragmentShader("BloomPass.Combine", "shaders/BloomCombine.frag");
	BloomPass.CombineProgram = CreateProgram("BloomPass.CombineProgram", PresentPass.PPStep, BloomPass.Combine);
	BloomPass.BlurVertical = CreateFragmentShader("BloomPass.BlurVertical", "shaders/Blur.frag", { "BLUR_VERTICAL" });
	BloomPass.BlurVerticalProgram = CreateProgram("BloomPass.BlurVerticalProgram", PresentPass.PPStep, BloomPass.BlurVertical);
	BloomPass.BlurHorizontal = CreateFragmentShader("BloomPass.BlurHorizontal", "shaders/Blur.frag", { "BLUR_HORIZONTAL" });
	BloomPass.BlurHorizontalProgram = CreateProgram("BloomPass.BlurHorizontalProgram", PresentPass.PPStep, BloomPass.BlurHorizontal);

	BloomPass.ConstantBuffer = CreateBuffer(GL_UNIFORM_BUFFER, GL_STREAM_DRAW, nullptr, sizeof(GLBloomPushConstants), "BloomPass.ConstantBuffer");

	GLBlendDesc blendDesc = {};
	blendDesc.RenderTarget[0].RenderTargetWriteMask = true;
	blendDesc.RenderTarget[0].BlendEnable = true;
	blendDesc.RenderTarget[0].BlendOp = GL_FUNC_ADD;
	blendDesc.RenderTarget[0].BlendOpAlpha = GL_FUNC_ADD;
	blendDesc.RenderTarget[0].SrcBlend = GL_ONE;
	blendDesc.RenderTarget[0].SrcBlendAlpha = GL_ONE;
	blendDesc.RenderTarget[0].DestBlend = GL_ONE;
	blendDesc.RenderTarget[0].DestBlendAlpha = GL_ONE;
	BloomPass.AdditiveBlendState = CreateBlendState(blendDesc);
}

void GLRenderDevice::CreatePresentPass()
{
	std::vector<vec2> positions =
	{
		vec2(-1.0, -1.0),
		vec2( 1.0, -1.0),
		vec2(-1.0,  1.0),
		vec2(-1.0,  1.0),
		vec2( 1.0, -1.0),
		vec2( 1.0,  1.0)
	};

	PresentPass.PPStepVertexBuffer = CreateBuffer(GL_ARRAY_BUFFER, GL_STATIC_DRAW, positions.data(), positions.size() * sizeof(vec2), "PresentPass.PPStepVertexBuffer");
	PresentPass.PresentConstantBuffer = CreateBuffer(GL_UNIFORM_BUFFER, GL_STREAM_DRAW, nullptr, sizeof(GLPresentPushConstants), "PresentPass.PresentConstantBuffer");

	PresentPass.PPStepLayout = std::make_shared<GLInputLayout>();
	glBindVertexArray(PresentPass.PPStepLayout->Handle);
	SetDebugName(PresentPass.PPStepLayout, "PresentPass.PPStepLayout");
	glBindBuffer(GL_ARRAY_BUFFER, PresentPass.PPStepVertexBuffer->Handle);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(vec2), (const void*)offsetof(vec2, x));
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	PresentPass.PPStep = CreateVertexShader("PresentPass.PPStep", "shaders/PPStep.vert");

	static const char* transferFunctions[2] = { nullptr, "HDR_MODE" };
	static const char* gammaModes[2] = { "GAMMA_MODE_D3D9", "GAMMA_MODE_XOPENGL" };
	static const char* colorModes[2] = { nullptr, "COLOR_CORRECT" };
	for (int i = 0; i < 8; i++)
	{
		std::vector<std::string> defines;
		if (transferFunctions[i & 1]) defines.push_back(transferFunctions[i & 1]);
		if (gammaModes[(i >> 1) & 1]) defines.push_back(gammaModes[(i >> 1) & 1]);
		if (colorModes[(i >> 2) & 1]) defines.push_back(colorModes[(i >> 2) & 1]);

		PresentPass.Present[i] = CreateFragmentShader("PresentPass.Present", "shaders/Present.frag", defines);
		PresentPass.PresentProgram[i] = CreateProgram("PresentPass.PresentProgram", PresentPass.PPStep, PresentPass.Present[i]);
	}

	static const float ditherdata[64] =
	{
		.0078125, .2578125, .1328125, .3828125, .0234375, .2734375, .1484375, .3984375,
		.7578125, .5078125, .8828125, .6328125, .7734375, .5234375, .8984375, .6484375,
		.0703125, .3203125, .1953125, .4453125, .0859375, .3359375, .2109375, .4609375,
		.8203125, .5703125, .9453125, .6953125, .8359375, .5859375, .9609375, .7109375,
		.0390625, .2890625, .1640625, .4140625, .0546875, .3046875, .1796875, .4296875,
		.7890625, .5390625, .9140625, .6640625, .8046875, .5546875, .9296875, .6796875,
		.1015625, .3515625, .2265625, .4765625, .1171875, .3671875, .2421875, .4921875,
		.8515625, .6015625, .9765625, .7265625, .8671875, .6171875, .9921875, .7421875
	};

	PresentPass.DitherTexture = std::make_shared<GLTexture>();
	glBindTexture(GL_TEXTURE_2D, PresentPass.DitherTexture->Handle);
	SetDebugName(PresentPass.DitherTexture, "PresentPass.DitherTexture");
	glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, 8, 8, 0, GL_RED, GL_FLOAT, ditherdata);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
	ThrowIfGLError("CreateTexture2D(DitherTexture) failed");

	// The image scaled up to the window filtered and held at its edges; the
	// dither tiled texel for texel
	auto createSampler = [&](GLint filter, GLint addressmode, const char* name)
	{
		auto sampler = std::make_shared<GLSampler>();
		glBindSampler(0, sampler->Handle); // the name becomes a sampler object at its first bind
		SetDebugName(sampler, name);
		glSamplerParameteri(sampler->Handle, GL_TEXTURE_MIN_FILTER, filter);
		glSamplerParameteri(sampler->Handle, GL_TEXTURE_MAG_FILTER, filter);
		glSamplerParameteri(sampler->Handle, GL_TEXTURE_WRAP_S, addressmode);
		glSamplerParameteri(sampler->Handle, GL_TEXTURE_WRAP_T, addressmode);
		glBindSampler(0, 0);
		ThrowIfGLError("Could not create sampler");
		return sampler;
	};
	PresentPass.PPLinearClamp = createSampler(GL_LINEAR, GL_CLAMP_TO_EDGE, "PresentPass.PPLinearClamp");
	PresentPass.PPNearestRepeat = createSampler(GL_NEAREST, GL_REPEAT, "PresentPass.PPNearestRepeat");

	GLBlendDesc blendDesc = {};
	blendDesc.RenderTarget[0].RenderTargetWriteMask = true;
	PresentPass.BlendState = CreateBlendState(blendDesc);

	GLDepthStencilDesc depthStencilDesc = {};
	depthStencilDesc.DepthFunc = GL_ALWAYS;
	PresentPass.DepthStencilState = CreateDepthStencilState(depthStencilDesc);

	GLRasterizerDesc rasterizerDesc = {};
	rasterizerDesc.CullEnable = false;
	PresentPass.RasterizerState = CreateRasterizerState(rasterizerDesc);
}

void GLRenderDevice::Flush(bool AllowPrecache)
{
	DrawBatches();
	ClearTextureCache();

	if (AllowPrecache && UsePrecache)
		PrecacheOnFlip = 1;
}

// The staging arrays from their start, nothing queued from them
void GLRenderDevice::ResetVertices()
{
	if (StagingVertices.empty())
	{
		StagingVertices.resize(SceneVertexBufferSize);
		StagingIndexes.resize(SceneIndexBufferSize);
	}

	// The batch starts with them: a start left past 0 queued a batch
	// ending before it, a negative count for glDrawElements
	GLSceneVertexPos = 0;
	SceneIndexPos = 0;
	Batch.SceneIndexStart = 0;

	SceneVertices = StagingVertices.data();
	SceneIndexes = StagingIndexes.data();
}

void GLRenderDevice::SetLODBias(float bias)
{
	// GL ES's goes into the scene shader's source as a number (LOD_BIAS),
	// where nan or inf would not compile: a NaN left out and the bias held
	// to +-16, as desktop GL's sampler holds it to GL_MAX_TEXTURE_LOD_BIAS
	// (a guard of ours, bugs.md REN.90)
	if (IsGLES)
	{
		if (std::isnan(bias))
			return;
		if (bias > 16.0f)
			bias = 16.0f;
		else if (bias < -16.0f)
			bias = -16.0f;
	}
	if (bias != LODBias)
	{
		LODBias = bias;
		LODBiasChanged = true;
	}
}

// A new mip bias (SetLODBias): desktop GL's samplers made again; GL ES's
// scene programs, which hold it, made again and each pipeline pointed at its
// new one
void GLRenderDevice::ApplyLODBias()
{
	if (!IsGLES)
	{
		ReleaseSceneSamplers();
		CreateSceneSamplers();
	}
	else
	{
		std::shared_ptr<GLProgram> oldPlain = ScenePass.ShaderProgram, oldAlphaTest = ScenePass.ShaderProgramAlphaTest;
		CreateSceneShaders();
		auto repoint = [&](ScenePipelineState& pipeline)
		{
			if (pipeline.ShaderProgram == oldPlain.get())
				pipeline.ShaderProgram = ScenePass.ShaderProgram.get();
			else if (pipeline.ShaderProgram == oldAlphaTest.get())
				pipeline.ShaderProgram = ScenePass.ShaderProgramAlphaTest.get();
		};
		for (auto& pipeline : ScenePass.Pipelines) repoint(pipeline);
		for (auto& pipeline : ScenePass.BiasedPipelines) repoint(pipeline);
		for (auto& pipeline : ScenePass.AwayPipelines) repoint(pipeline);
		for (auto& pipeline : ScenePass.LinePipeline) repoint(pipeline);
	}
	ForgetDrawState();
	LODBiasChanged = false;
}

void GLRenderDevice::Lock(vec4 InFlashScale, vec4 InFlashFog, vec4 ScreenClear)
{
	// A GPU reset ends the game with its cause, as a lost Vulkan device
	// does: the context draws nothing again (bugs.md REN.80, D.93)
	if (GetResetStatus)
	{
		GLenum status = GetResetStatus();
		if (status != GL_NO_ERROR)
			throw std::runtime_error(std::string("the OpenGL context was lost to a GPU reset (") +
				(status == GL_GUILTY_CONTEXT_RESET ? "GL_GUILTY_CONTEXT_RESET" : status == GL_INNOCENT_CONTEXT_RESET ? "GL_INNOCENT_CONTEXT_RESET" : "GL_UNKNOWN_CONTEXT_RESET") + ")");
	}

	FrameSerial++;

	// The frame's counts begin again (GetFrameStats)
	Stats = {};
	DrawTimes = {};
	Textures->CacheStats.BeginFrame();

	if (LODBiasChanged)
		ApplyLODBias();

	// A new window size changes the scene buffers alone (below): the textures
	// stay, as the Vulkan device keeps them, where SetRes's flush sent each
	// one up again at every step of a resize and, with UsePrecache, had the
	// next frame precache the level
	if (Viewport->GetNativePixelWidth() != CurrentSizeX || Viewport->GetNativePixelHeight() != CurrentSizeY)
	{
		CurrentSizeX = Viewport->GetNativePixelWidth();
		CurrentSizeY = Viewport->GetNativePixelHeight();
	}

	nulltex = Textures->GetNullTexture();

	int wantedBufferCount = UseVSync ? 2 : 3;
	if (BufferCount != wantedBufferCount)
	{
		BufferCount = wantedBufferCount;
	}

	if (CurrentSizeX && CurrentSizeY)
	{
		try
		{
			// The scene buffers live at the render size (the window's times
			// Performance.RenderScale); the present pass scales them up.
			MakeSceneBuffers();
		}
		catch (const std::exception& e)
		{
			// Refused at every render scale down to the least
			// (MakeSceneBuffers), or a GPU reset met on the way: the game
			// ends with the reason, as the Vulkan device's does, where every
			// frame was skipped, the window black or frozen with no word
			// (bugs.md REN.76)
			if (GetResetStatus && GetResetStatus() != GL_NO_ERROR)
				throw std::runtime_error(std::string("the OpenGL context was lost to a GPU reset: ") + e.what());
			throw std::runtime_error(std::string("the scene's buffers could not be made at any render scale: ") + e.what());
		}
	}

	FlashScale = InFlashScale;
	FlashFog = InFlashFog;

	float color[4] = { ScreenClear.x, ScreenClear.y, ScreenClear.z, ScreenClear.w };
	glBindFramebuffer(GL_FRAMEBUFFER, SceneBuffers.Framebuffer->Handle);
	{ GLenum glAtt = GL_COLOR_ATTACHMENT0; glDrawBuffers(1, &glAtt); } // ES has only glDrawBuffers

	GLViewport viewport = {};
	viewport.Width = (float)SceneBuffers.Width;
	viewport.Height = (float)SceneBuffers.Height;
	viewport.MaxDepth = 1.0f;
	SetViewport(viewport);

	glDisable(GL_BLEND);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glDepthMask(GL_TRUE);
	glEnable(GL_DEPTH_TEST);

	glClearColor(color[0], color[1], color[2], color[3]);
	glClearDepthf(1.0f); // ES has only the f variant; desktop 4.2+ core
	//glClearStencil(0);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT /* | GL_STENCIL_BUFFER_BIT*/);

	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ScenePass.IndexBuffer->Handle);
	glBindVertexArray(ScenePass.InputLayout->Handle);

	GLBuffer* cbs[1] = { ScenePass.ConstantBuffer.get() };
	SetUniformBuffers(0, 1, cbs);
	SetRasterizerState(ScenePass.RasterizerState[SceneBuffers.Multisample > 1].get());

	// The queue begins empty, at a node of the whole scene with no clip, the
	// constants the last frame left: the frame's first scene node sets its
	// own before anything is drawn
	QueuedBatches.clear();
	QueuedNodes.clear();
	SceneViewport = viewport;
	PushSceneNode(false, false);
	ResetVertices();

	IsLocked = true;
	ForgetDrawState();

	LogFrameGLErrors("Lock failed");
}

GLPresentPushConstants GLRenderDevice::GetGLPresentPushConstants()
{
	GLPresentPushConstants pushconstants = {};
	pushconstants.HdrScale = 0.8f + HdrScale * (3.0f / 255.0f);
	float brightness = clamp(Brightness * GammaScale, 0.05f, 2.99f);

	if (GammaMode == 0)
	{
		float invGammaRed = 1.0f / std::max(brightness + GammaOffset + GammaOffsetRed, 0.001f);
		float invGammaGreen = 1.0f / std::max(brightness + GammaOffset + GammaOffsetGreen, 0.001f);
		float invGammaBlue = 1.0f / std::max(brightness + GammaOffset + GammaOffsetBlue, 0.001f);
		pushconstants.GammaCorrection = vec4(invGammaRed, invGammaGreen, invGammaBlue, 0.0f);
	}
	else
	{
		float invGammaRed = 1.0f / std::max(GammaOffset + GammaOffsetRed + 1.0f, 0.001f);
		float invGammaGreen = 1.0f / std::max(GammaOffset + GammaOffsetGreen + 1.0f, 0.001f);
		float invGammaBlue = 1.0f / std::max(GammaOffset + GammaOffsetBlue + 1.0f, 0.001f);
		pushconstants.GammaCorrection = vec4(invGammaRed, invGammaGreen, invGammaBlue, brightness);
	}

	pushconstants.Contrast = Contrast;
	pushconstants.Saturation = Saturation;

	return pushconstants;
}

void GLRenderDevice::Unlock(bool Blit)
{
	if (!IsLocked) // Don't trust the engine.
		return;

	DrawBatches();

	LogFrameGLErrors("Drawing failed");

	SetClipDistance(false);
	ClipDiscardOn = false;

	if (Blit)
	{
		glBindFramebuffer(GL_READ_FRAMEBUFFER, SceneBuffers.Framebuffer->Handle);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, SceneBuffers.PPFramebuffer[0]->Handle);
		{ GLenum glAtt = GL_COLOR_ATTACHMENT0; glDrawBuffers(1, &glAtt); } // ES has only glDrawBuffers
		glReadBuffer(GL_COLOR_ATTACHMENT0);
		// Scene to PP at the render size; the present draw below samples it
		// over the whole window and so scales it up.
		glBlitFramebuffer(0, 0, SceneBuffers.Width, SceneBuffers.Height, 0, 0, SceneBuffers.Width, SceneBuffers.Height, GL_COLOR_BUFFER_BIT, GL_NEAREST);

		GLPresentPushConstants pushconstants = GetGLPresentPushConstants();

		// Select present shader based on what the user is actually using
		int presentShader = 0;
		if (ActiveHdr) presentShader |= 1;
		if (GammaMode == 1) presentShader |= 2;
		if (pushconstants.Contrast != 1.0f || pushconstants.Saturation != 1.0f) presentShader |= 4;

		glBindFramebuffer(GL_FRAMEBUFFER, 0);
		{ GLenum glBack = GL_BACK; glDrawBuffers(1, &glBack); } // ES has only glDrawBuffers
		glReadBuffer(GL_BACK);
		glUseProgram(PresentPass.PresentProgram[presentShader]->Handle);

		GLViewport viewport = {};
		viewport.Width = (float)CurrentSizeX;
		viewport.Height = (float)CurrentSizeY;
		viewport.MaxDepth = 1.0f;
		SetViewport(viewport);

		glBindVertexArray(PresentPass.PPStepLayout->Handle);

		SetBufferData(GL_UNIFORM_BUFFER, GL_STREAM_DRAW, PresentPass.PresentConstantBuffer.get(), &pushconstants, sizeof(GLPresentPushConstants));

		SetRasterizerState(PresentPass.RasterizerState.get());
		GLBuffer* cbs[1] = { PresentPass.PresentConstantBuffer.get() };
		SetUniformBuffers(0, 1, cbs);
		GLTexture2D* psResources[] = { SceneBuffers.PPImage[0].get(), PresentPass.DitherTexture.get() };
		GLSampler* psSamplers[] = { PresentPass.PPLinearClamp.get(), PresentPass.PPNearestRepeat.get() };
		SetTextures(0, 2, psResources);
		SetSamplers(0, 2, psSamplers);
		SetDepthStencilState(PresentPass.DepthStencilState.get());
		SetBlendState(PresentPass.BlendState.get());
		glDrawArrays(GL_TRIANGLES, 0, 6);

		// The swap interval set as UseVSync first comes or changes, not every
		// frame: SDL's EGL path refused -1 with an error each time before the
		// retry with 1, and its GLX path queried the drawable and set it
		// twice; the interval stays the window's surface's
		if (SwapIntervalVSync != (int)UseVSync)
		{
			if (UseVSync)
			{
				// Adaptive vsync where the driver has it
				if (!Viewport->SetGLSwapInterval(-1))
					Viewport->SetGLSwapInterval(1);
			}
			else
			{
				Viewport->SetGLSwapInterval(0);
			}
			SwapIntervalVSync = (int)UseVSync;
		}

		Viewport->SwapGLBuffers();

		Batch.Pipeline = nullptr;
		Batch.Tex = nullptr;
		Batch.Lightmap = nullptr;
		Batch.Detailtex = nullptr;
		Batch.Macrotex = nullptr;
		Batch.SceneIndexStart = 0;
	}


	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	{ GLenum glBack = GL_BACK; glDrawBuffers(1, &glBack); } // ES has only glDrawBuffers
	glReadBuffer(GL_BACK);

	IsLocked = false;
	ForgetDrawState();

	LogFrameGLErrors("Unlock failed");
}


void GLRenderDevice::DrawComplexSurface(SceneNode* Frame, SurfaceInfo& Surface, SurfaceFacet& Facet)
{
	StatClock drawClock(DrawTimes.Surfaces, TimeDraws);
	if (!IsLocked) // a frame whose Lock failed (its scene buffers' resize): nothing is bound for it
		return;
	uint32_t PolyFlags = ApplyPrecedenceRules(Surface.PolyFlags);

	ComplexSurfaceInfo info;
	info.facet = &Facet;
	info.tex = Textures->GetTexture(Surface.Texture, !!(PolyFlags & PF_Masked));
	info.lightmap = Textures->GetTexture(Surface.LightMap, false);
	info.macrotex = Textures->GetTexture(Surface.MacroTexture, false);
	info.detailtex = Textures->GetTexture(Surface.DetailTexture, false);
	info.fogmap = (Surface.FogMap && Surface.FogMap->NumMips > 0 && !Surface.FogMap->Mips[0].Data.empty()) ?
		Textures->GetTexture(Surface.FogMap, false) : nulltex;
	info.editorcolor = nullptr;
	auto panMult = [](const TextureInfo* t)
	{
		return t ? vec4(t->Pan.x, t->Pan.y, 1.0f / (t->UScale * t->USize), 1.0f / (t->VScale * t->VSize)) : vec4(0.0f);
	};
	info.texPanMult = panMult(Surface.Texture);
	info.macroPanMult = panMult(Surface.MacroTexture);

	if (Surface.DetailTexture && Surface.FogMap) info.detailtex = nulltex;

	if (info.fogmap != nulltex)
		info.detailtex = info.fogmap;

	SetPipeline(PolyFlags, Surface.DepthBias);
	SetDescriptorSet(PolyFlags, info);

	DrawComplexSurfaceFaces(info);

	Stats.ComplexSurfaces++;
}

void GLRenderDevice::DrawComplexSurfaceFaces(const ComplexSurfaceInfo& info)
{
	if (info.facet->VertexCount < 3)
		return;

	uint32_t flags = 0;
	if (info.lightmap != nulltex) flags |= 1;
	if (info.macrotex != nulltex) flags |= 2;
	if (info.detailtex != nulltex && info.fogmap == nulltex) flags |= 4;
	if (info.fogmap != nulltex) flags |= 8;
	if (LightMode == 1) flags |= 64;

	vec3 xaxis = info.facet->MapCoords.XAxis;
	vec3 yaxis = info.facet->MapCoords.YAxis;
	float UDot = dot(xaxis, info.facet->MapCoords.Origin);
	float VDot = dot(yaxis, info.facet->MapCoords.Origin);

	float UPan = UDot + info.texPanMult.x;
	float VPan = VDot + info.texPanMult.y;
	float LMUPan = UDot + info.lightmap->PanX - 0.5f * info.lightmap->UScale;
	float LMVPan = VDot + info.lightmap->PanY - 0.5f * info.lightmap->VScale;
	float MacroUPan = UDot + info.macroPanMult.x;
	float MacroVPan = VDot + info.macroPanMult.y;
	float DetailUPan = UDot + (info.fogmap == nulltex ? info.detailtex->PanX : info.fogmap->PanX - 0.5f * info.fogmap->UScale);
	float DetailVPan = VDot + (info.fogmap == nulltex ? info.detailtex->PanY : info.fogmap->PanY - 0.5f * info.fogmap->VScale);

	float UMult = info.texPanMult.z;
	float VMult = info.texPanMult.w;
	float LMUMult = info.lightmap->UMult;
	float LMVMult = info.lightmap->VMult;
	float MacroUMult = info.macroPanMult.z;
	float MacroVMult = info.macroPanMult.w;
	float DetailUMult = info.fogmap == nulltex ? info.detailtex->UMult : info.fogmap->UMult;
	float DetailVMult = info.fogmap == nulltex ? info.detailtex->VMult : info.fogmap->VMult;

	vec4 color = info.editorcolor ? *info.editorcolor : vec4(1.0f);

	auto pts = info.facet->Vertices;
	uint32_t vcount = info.facet->VertexCount;

	uint32_t icount = (vcount - 2) * 3;
	auto alloc = ReserveVertices(vcount, icount);
	if (alloc.vptr)
	{
		GLSceneVertex* vptr = alloc.vptr;
		uint32_t* iptr = alloc.iptr;
		uint32_t vpos = alloc.vpos;

		for (uint32_t i = 0; i < vcount; i++)
		{
			vec3 point = pts[i];
			float u = dot(xaxis, point);
			float v = dot(yaxis, point);

			vptr->Flags = flags;
			vptr->Position.x = point.x;
			vptr->Position.y = point.y;
			vptr->Position.z = point.z;
			vptr->TexCoord.s = (u - UPan) * UMult;
			vptr->TexCoord.t = (v - VPan) * VMult;
			vptr->TexCoord2.s = (u - LMUPan) * LMUMult;
			vptr->TexCoord2.t = (v - LMVPan) * LMVMult;
			vptr->TexCoord3.s = (u - MacroUPan) * MacroUMult;
			vptr->TexCoord3.t = (v - MacroVPan) * MacroVMult;
			vptr->TexCoord4.s = (u - DetailUPan) * DetailUMult;
			vptr->TexCoord4.t = (v - DetailVPan) * DetailVMult;
			vptr->Color = color;
			vptr++;
		}

		for (uint32_t i = vpos + 2; i < vpos + vcount; i++)
		{
			*(iptr++) = vpos;
			*(iptr++) = i - 1;
			*(iptr++) = i;
		}

		UseVertices(vcount, icount);
	}
}

// A Gouraud polygon's or triangles' scene vertices; modulated ones white
static void WriteGouraudVertices(GLSceneVertex* vertex, const GouraudVertex* Pts, int NumPts, uint32_t PolyFlags, int flags, float UMult, float VMult)
{
	bool modulated = (PolyFlags & PF_Modulated) != 0;
	for (int i = 0; i < NumPts; i++)
	{
		const GouraudVertex* P = Pts + i;
		vertex->Flags = flags;
		vertex->Position.x = P->Point.x;
		vertex->Position.y = P->Point.y;
		vertex->Position.z = P->Point.z;
		vertex->TexCoord.s = P->UV.x * UMult;
		vertex->TexCoord.t = P->UV.y * VMult;
		vertex->TexCoord2.s = P->Fog.x;
		vertex->TexCoord2.t = P->Fog.y;
		vertex->TexCoord3.s = P->Fog.z;
		vertex->TexCoord3.t = P->Fog.w;
		vertex->TexCoord4.s = 0.0f;
		vertex->TexCoord4.t = 0.0f;
		vertex->Color.r = modulated ? 1.0f : P->Light.x;
		vertex->Color.g = modulated ? 1.0f : P->Light.y;
		vertex->Color.b = modulated ? 1.0f : P->Light.z;
		vertex->Color.a = 1.0f;
		vertex++;
	}
}

void GLRenderDevice::DrawGouraudPolygon(SceneNode* Frame, TextureInfo& Info, const GouraudVertex* Pts, int NumPts, uint32_t PolyFlags)
{
	StatClock drawClock(DrawTimes.Polygons, TimeDraws);
	if (!IsLocked) // a frame whose Lock failed (its scene buffers' resize): nothing is bound for it
		return;
	if (NumPts < 3) return; // This can apparently happen!!

	PolyFlags = ApplyPrecedenceRules(PolyFlags);

	GLCachedTexture* tex = Textures->GetTexture(&Info, !!(PolyFlags & PF_Masked));

	SetPipeline(PolyFlags);
	SetDescriptorSet(PolyFlags, tex);

	float UMult = tex->UMult;
	float VMult = tex->VMult;

	int flags = (PolyFlags & (PF_RenderFog | PF_Translucent | PF_Modulated)) == PF_RenderFog ? 16 : 0;
	if ((PolyFlags & (PF_Translucent | PF_Modulated)) == 0 && LightMode == 2) flags |= 32;

	auto alloc = ReserveVertices(NumPts, (NumPts - 2) * 3);
	if (alloc.vptr)
	{
		uint32_t* iptr = alloc.iptr;
		uint32_t vpos = alloc.vpos;

		WriteGouraudVertices(alloc.vptr, Pts, NumPts, PolyFlags, flags, UMult, VMult);

		uint32_t vstart = vpos;
		uint32_t vcount = NumPts;
		for (uint32_t i = vstart + 2; i < vstart + vcount; i++)
		{
			*(iptr++) = vstart;
			*(iptr++) = i - 1;
			*(iptr++) = i;
		}

		UseVertices(NumPts, (NumPts - 2) * 3);
	}

	Stats.GouraudPolygons++;
}

void GLRenderDevice::DrawGouraudTriangles(SceneNode* Frame, TextureInfo& Info, const GouraudVertex* Pts, int NumTris, uint32_t PolyFlags)
{
	StatClock drawClock(DrawTimes.Polygons, TimeDraws);
	if (!IsLocked) // a frame whose Lock failed (its scene buffers' resize): nothing is bound for it
		return;
	if (NumTris <= 0) return;

	// What DrawGouraudPolygon does for each triangle, with the texture and
	// the pipeline looked up once for all of them
	uint32_t requestedFlags = PolyFlags;
	PolyFlags = ApplyPrecedenceRules(PolyFlags);

	GLCachedTexture* tex = Textures->GetTexture(&Info, !!(PolyFlags & PF_Masked));

	SetPipeline(PolyFlags);
	SetDescriptorSet(PolyFlags, tex);

	int flags = (PolyFlags & (PF_RenderFog | PF_Translucent | PF_Modulated)) == PF_RenderFog ? 16 : 0;
	if ((PolyFlags & (PF_Translucent | PF_Modulated)) == 0 && LightMode == 2) flags |= 32;

	int NumPts = NumTris * 3;
	auto alloc = ReserveVertices(NumPts, NumPts);
	if (!alloc.vptr)
	{
		// More than the whole buffer: one triangle at a time, as before
		RenderDevice::DrawGouraudTriangles(Frame, Info, Pts, NumTris, requestedFlags);
		return;
	}

	WriteGouraudVertices(alloc.vptr, Pts, NumPts, PolyFlags, flags, tex->UMult, tex->VMult);

	uint32_t* iptr = alloc.iptr;
	for (uint32_t i = 0; i < (uint32_t)NumPts; i++)
		*(iptr++) = alloc.vpos + i;

	UseVertices(NumPts, NumPts);

	Stats.GouraudPolygons += NumTris;
}

void GLRenderDevice::DrawTile(SceneNode* Frame, TextureInfo& Info, float X, float Y, float XL, float YL, float U, float V, float UL, float VL, float Z, vec4 Color, vec4 Fog, uint32_t PolyFlags)
{
	StatClock drawClock(DrawTimes.Tiles, TimeDraws);
	if (!IsLocked) // a frame whose Lock failed (its scene buffers' resize): nothing is bound for it
		return;
	PolyFlags = ApplyPrecedenceRules(TileFlags(Info, PolyFlags));

	if (PolyFlags == PF_SubpixelFont)
	{
		AddDrawBatch();
		Batch.BlendConstants[0] = Color.x;
		Batch.BlendConstants[1] = Color.y;
		Batch.BlendConstants[2] = Color.z;
		Batch.BlendConstants[3] = Color.w;
		Color = vec4(1.0f);
	}

	GLCachedTexture* tex = Textures->GetTexture(&Info, !!(PolyFlags & PF_Masked));
	float UMult = tex->UMult;
	float VMult = tex->VMult;
	float u0 = U * UMult;
	float v0 = V * VMult;
	float u1 = (U + UL) * UMult;
	float v1 = (V + VL) * VMult;
	bool clamp = (u0 >= 0.0f && u1 <= 1.00001f && v0 >= 0.0f && v1 <= 1.00001f);

	SetPipeline(PolyFlags);
	SetDescriptorSet(PolyFlags, tex, clamp);

	if (SceneBuffers.Multisample > 1)
	{
		XL = std::floor(X + XL + 0.5f);
		YL = std::floor(Y + YL + 0.5f);
		X = std::floor(X + 0.5f);
		Y = std::floor(Y + 0.5f);
		XL = XL - X;
		YL = YL - Y;
	}

	auto alloc = ReserveVertices(4, 6);
	if (alloc.vptr)
	{
		GLSceneVertex* vptr = alloc.vptr;
		uint32_t* iptr = alloc.iptr;
		uint32_t vpos = alloc.vpos;

		float r, g, b, a;
		if (PolyFlags & PF_Modulated)
		{
			r = 1.0f;
			g = 1.0f;
			b = 1.0f;
		}
		else
		{
			r = Color.x;
			g = Color.y;
			b = Color.z;
		}
		a = 1.0f;

		float rfx2z = RFX2 * Z;
		float rfy2z = RFY2 * Z;
		X -= Frame->FX2;
		Y -= Frame->FY2;
		XL += X;
		YL += Y;
		U *= UMult;
		UL = U + UL * UMult;
		V *= VMult;
		VL = V + VL * VMult;

		vptr[0].Flags = 0;
		vptr[0].Position.x = rfx2z * X;
		vptr[0].Position.y = rfy2z * Y;
		vptr[0].Position.z = Z;
		vptr[0].TexCoord.s = U;
		vptr[0].TexCoord.t = V;
		vptr[0].TexCoord2.s = 0.0f;
		vptr[0].TexCoord2.t = 0.0f;
		vptr[0].TexCoord3.s = 0.0f;
		vptr[0].TexCoord3.t = 0.0f;
		vptr[0].TexCoord4.s = 0.0f;
		vptr[0].TexCoord4.t = 0.0f;
		vptr[0].Color.r = r;
		vptr[0].Color.g = g;
		vptr[0].Color.b = b;
		vptr[0].Color.a = a;

		vptr[1].Flags = 0;
		vptr[1].Position.x = rfx2z * XL;
		vptr[1].Position.y = rfy2z * Y;
		vptr[1].Position.z = Z;
		vptr[1].TexCoord.s = UL;
		vptr[1].TexCoord.t = V;
		vptr[1].TexCoord2.s = 0.0f;
		vptr[1].TexCoord2.t = 0.0f;
		vptr[1].TexCoord3.s = 0.0f;
		vptr[1].TexCoord3.t = 0.0f;
		vptr[1].TexCoord4.s = 0.0f;
		vptr[1].TexCoord4.t = 0.0f;
		vptr[1].Color.r = r;
		vptr[1].Color.g = g;
		vptr[1].Color.b = b;
		vptr[1].Color.a = a;

		vptr[2].Flags = 0;
		vptr[2].Position.x = rfx2z * XL;
		vptr[2].Position.y = rfy2z * YL;
		vptr[2].Position.z = Z;
		vptr[2].TexCoord.s = UL;
		vptr[2].TexCoord.t = VL;
		vptr[2].TexCoord2.s = 0.0f;
		vptr[2].TexCoord2.t = 0.0f;
		vptr[2].TexCoord3.s = 0.0f;
		vptr[2].TexCoord3.t = 0.0f;
		vptr[2].TexCoord4.s = 0.0f;
		vptr[2].TexCoord4.t = 0.0f;
		vptr[2].Color.r = r;
		vptr[2].Color.g = g;
		vptr[2].Color.b = b;
		vptr[2].Color.a = a;

		vptr[3].Flags = 0;
		vptr[3].Position.x = rfx2z * X;
		vptr[3].Position.y = rfy2z * YL;
		vptr[3].Position.z = Z;
		vptr[3].TexCoord.s = U;
		vptr[3].TexCoord.t = VL;
		vptr[3].TexCoord2.s = 0.0f;
		vptr[3].TexCoord2.t = 0.0f;
		vptr[3].TexCoord3.s = 0.0f;
		vptr[3].TexCoord3.t = 0.0f;
		vptr[3].TexCoord4.s = 0.0f;
		vptr[3].TexCoord4.t = 0.0f;
		vptr[3].Color.r = r;
		vptr[3].Color.g = g;
		vptr[3].Color.b = b;
		vptr[3].Color.a = a;

		iptr[0] = vpos;
		iptr[1] = vpos + 1;
		iptr[2] = vpos + 2;
		iptr[3] = vpos;
		iptr[4] = vpos + 2;
		iptr[5] = vpos + 3;

		UseVertices(4, 6);
	}

	Stats.Tiles++;
}

void GLRenderDevice::Draw3DLine(SceneNode* Frame, vec4 Color, uint32_t LineFlags, vec3 P1, vec3 P2)
{
	if (!IsLocked) // a frame whose Lock failed (its scene buffers' resize): nothing is bound for it
		return;
	// P1 = P1.TransformPointBy(Frame->Coords);
	// P2 = P2.TransformPointBy(Frame->Coords);
	bool occlude = !!(LineFlags & LINE_DepthCued);
	SetPipeline(&ScenePass.LinePipeline[occlude]);
	SetDescriptorSet(PF_Highlighted);
	vec4 color = vec4(Color.x, Color.y, Color.z, 1.0f);

	auto alloc = ReserveVertices(2, 2);
	if (alloc.vptr)
	{
		GLSceneVertex* vptr = alloc.vptr;
		uint32_t* iptr = alloc.iptr;
		uint32_t vpos = alloc.vpos;

		vptr[0] = { 0, vec3(P1.x, P1.y, P1.z), vec2(0.0f), vec2(0.0f), vec2(0.0f), vec2(0.0f), color };
		vptr[1] = { 0, vec3(P2.x, P2.y, P2.z), vec2(0.0f), vec2(0.0f), vec2(0.0f), vec2(0.0f), color };

		iptr[0] = vpos;
		iptr[1] = vpos + 1;

		UseVertices(2, 2);
	}
}

void GLRenderDevice::Draw2DLine(SceneNode* Frame, vec4 Color, uint32_t LineFlags, vec3 P1, vec3 P2)
{
	if (!IsLocked) // a frame whose Lock failed (its scene buffers' resize): nothing is bound for it
		return;
	bool occlude = !!(LineFlags & LINE_DepthCued);
	SetPipeline(&ScenePass.LinePipeline[occlude]);
	SetDescriptorSet(PF_Highlighted);
	vec4 color = vec4(Color.x, Color.y, Color.z, 1.0f);

	auto alloc = ReserveVertices(2, 2);
	if (alloc.vptr)
	{
		GLSceneVertex* vptr = alloc.vptr;
		uint32_t* iptr = alloc.iptr;
		uint32_t vpos = alloc.vpos;

		vptr[0] = { 0, vec3(RFX2 * P1.z * (P1.x - Frame->FX2), RFY2 * P1.z * (P1.y - Frame->FY2), P1.z), vec2(0.0f), vec2(0.0f), vec2(0.0f), vec2(0.0f), color };
		vptr[1] = { 0, vec3(RFX2 * P2.z * (P2.x - Frame->FX2), RFY2 * P2.z * (P2.y - Frame->FY2), P2.z), vec2(0.0f), vec2(0.0f), vec2(0.0f), vec2(0.0f), color };

		iptr[0] = vpos;
		iptr[1] = vpos + 1;

		UseVertices(2, 2);
	}
}

void GLRenderDevice::ClearZ()
{
	if (!IsLocked) // a frame whose Lock failed (its scene buffers' resize): nothing is bound for it
		return;
	DrawBatches();

	glDepthMask(GL_TRUE);
	glClearDepthf(1.0f); // ES has only the f variant
	glClear(GL_DEPTH_BUFFER_BIT);
	ForgetDrawState();
}

void GLRenderDevice::ReadPixels(TextureColor* Pixels)
{
	if (IsLocked)
		DrawBatches(); // what is read is the frame as drawn so far
	SetClipDistance(false);

	if (GammaCorrectScreenshots)
	{
		GLPresentPushConstants pushconstants = GetGLPresentPushConstants();

		// Select present shader based on what the user is actually using
		int presentShader = 0;
		if (ActiveHdr) presentShader |= 1;
		if (GammaMode == 1) presentShader |= 2;
		if (pushconstants.Contrast != 1.0f || pushconstants.Saturation != 1.0f) presentShader |= 4;

		glBindFramebuffer(GL_FRAMEBUFFER, SceneBuffers.PPFramebuffer[1]->Handle);
		{ GLenum glAtt = GL_COLOR_ATTACHMENT0; glDrawBuffers(1, &glAtt); } // ES has only glDrawBuffers
		glReadBuffer(GL_COLOR_ATTACHMENT0);
		glUseProgram(PresentPass.PresentProgram[presentShader]->Handle);

		GLViewport viewport = {};
		viewport.Width = (float)SceneBuffers.Width;
		viewport.Height = (float)SceneBuffers.Height;
		viewport.MaxDepth = 1.0f;
		SetViewport(viewport);

		glBindVertexArray(PresentPass.PPStepLayout->Handle);

		SetBufferData(GL_UNIFORM_BUFFER, GL_STREAM_DRAW, PresentPass.PresentConstantBuffer.get(), &pushconstants, sizeof(GLPresentPushConstants));

		GLBuffer* cbs[1] = { PresentPass.PresentConstantBuffer.get() };
		GLTexture2D* psResources[] = { SceneBuffers.PPImage[0].get(), PresentPass.DitherTexture.get() };
		GLSampler* psSamplers[] = { PresentPass.PPLinearClamp.get(), PresentPass.PPNearestRepeat.get() };
		SetRasterizerState(PresentPass.RasterizerState.get());
		SetUniformBuffers(0, 1, cbs);
		SetTextures(0, 2, psResources);
		SetSamplers(0, 2, psSamplers);
		SetDepthStencilState(PresentPass.DepthStencilState.get());
		SetBlendState(PresentPass.BlendState.get());
		glDrawArrays(GL_TRIANGLES, 0, 6);
	}

	// Read the frame back and hand the engine blue, green, red, alpha, top
	// row first -- the same bytes the Vulkan device's readback gives.
	// The frame the player saw is PPImage[0]; with GammaCorrectScreenshots the
	// present pass above has drawn it into PPImage[1]. The GL scene buffers
	// store the frame top-row-first in their rows (the engine's Y-down
	// convention flows through the device's viewport and tile math), so the
	// direct read of PPImage[0] needs no flip -- verified against the Vulkan
	// device's shots. PPImage[1] is the present pass's output, which samples
	// with 1.0 - texCoord.y: it IS mirrored, and its read flips back.
	GLFramebuffer* fb = GammaCorrectScreenshots ? SceneBuffers.PPFramebuffer[1].get() : SceneBuffers.PPFramebuffer[0].get();
	glBindFramebuffer(GL_FRAMEBUFFER, fb->Handle);
	glReadBuffer(GL_COLOR_ATTACHMENT0);

	int w = SceneBuffers.Width;
	int h = SceneBuffers.Height;
	if (ActiveHdr)
	{
		std::vector<float> col((size_t)w * h * 4);
		glReadPixels(0, 0, w, h, GL_RGBA, GL_FLOAT, col.data());
		LogFrameGLErrors("ReadPixels failed");

		for (int y = 0; y < h; y++)
		{
			const float* src = &col[(size_t)(GammaCorrectScreenshots ? (h - 1 - y) : y) * w * 4];
			TextureColor* dest = Pixels + (size_t)y * w;
			for (int x = 0; x < w; x++)
			{
				dest[x].R = (uint8_t)clamp(std::round(src[x * 4 + 2] * 255.0f), 0.0f, 255.0f);
				dest[x].G = (uint8_t)clamp(std::round(src[x * 4 + 1] * 255.0f), 0.0f, 255.0f);
				dest[x].B = (uint8_t)clamp(std::round(src[x * 4 + 0] * 255.0f), 0.0f, 255.0f);
				dest[x].A = (uint8_t)clamp(std::round(src[x * 4 + 3] * 255.0f), 0.0f, 255.0f);
			}
		}
	}
	else if (SceneBuffers.ColorFormat == GL_RGB10_A2)
	{
		std::vector<uint32_t> col((size_t)w * h);
		glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, col.data());
		LogFrameGLErrors("ReadPixels failed");

		for (int y = 0; y < h; y++)
			TenBitRowToBytes(&col[(size_t)(GammaCorrectScreenshots ? (h - 1 - y) : y) * w], Pixels + (size_t)y * w, w, y, GammaCorrectScreenshots);
	}
	else
	{
		std::vector<uint8_t> col((size_t)w * h * 4);
		glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, col.data());
		LogFrameGLErrors("ReadPixels failed");

		for (int y = 0; y < h; y++)
		{
			const uint8_t* src = &col[(size_t)(GammaCorrectScreenshots ? (h - 1 - y) : y) * w * 4];
			TextureColor* dest = Pixels + (size_t)y * w;
			for (int x = 0; x < w; x++)
			{
				dest[x].R = src[x * 4 + 2];
				dest[x].G = src[x * 4 + 1];
				dest[x].B = src[x * 4 + 0];
				dest[x].A = src[x * 4 + 3];
			}
		}
	}

	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	ForgetDrawState();
}

void GLRenderDevice::EndFlash()
{
	if (!IsLocked) // a frame whose Lock failed (its scene buffers' resize): nothing is bound for it
		return;
	if (FlashScale != vec4(0.5f, 0.5f, 0.5f, 0.0f) || FlashFog != vec4(0.0f, 0.0f, 0.0f, 0.0f))
	{
		AddDrawBatch();

		vec4 color(FlashFog.x, FlashFog.y, FlashFog.z, 1.0f - std::min(FlashScale.x * 2.0f, 1.0f));
		vec2 zero2(0.0f);

		SceneConstants.ObjectToProjection = mat4::identity();
		SceneConstants.ObjectToView = mat4::identity();
		SceneConstants.NearClip = vec4(0.0f, 0.0f, 0.0f, 0.0f);

		// A node of its own, the viewport and the clip the current one's
		PushSceneNode(QueuedNodes.back().ClipDistance, QueuedNodes.back().ClipDiscard);

		SetPipeline(PF_Highlighted);
		SetDescriptorSet(0);

		// The quad on the near plane, depth 0, so the depth test passes it
		// over everything drawn: GL's depth runs -1 to 1, and at 0 the quad
		// fell behind what the windows had drawn solid (their text, bars and
		// icons), which kept their full brightness under the flash. The
		// Vulkan and D3D11 devices' 0 is their near plane already.
		const float z = -1.0f;
		auto alloc = ReserveVertices(4, 6);
		if (alloc.vptr)
		{
			GLSceneVertex* vptr = alloc.vptr;
			uint32_t* iptr = alloc.iptr;
			uint32_t vpos = alloc.vpos;

			vptr[0] = { 0, vec3(-1.0f, -1.0f, z), zero2, zero2, zero2, zero2, color };
			vptr[1] = { 0, vec3(1.0f, -1.0f, z), zero2, zero2, zero2, zero2, color };
			vptr[2] = { 0, vec3(1.0f,  1.0f, z), zero2, zero2, zero2, zero2, color };
			vptr[3] = { 0, vec3(-1.0f,  1.0f, z), zero2, zero2, zero2, zero2, color };

			iptr[0] = vpos;
			iptr[1] = vpos + 1;
			iptr[2] = vpos + 2;
			iptr[3] = vpos;
			iptr[4] = vpos + 2;
			iptr[5] = vpos + 3;

			UseVertices(4, 6);
		}

		AddDrawBatch();
		if (CurrentFrame)
			SetSceneNode(CurrentFrame);
	}
}

void GLRenderDevice::SetSceneNode(SceneNode* Frame)
{
	AddDrawBatch(); // what was queued so far keeps the node before

	CurrentFrame = Frame;
	Aspect = Frame->FY / Frame->FX;
	RProjZ = (float)std::tan(radians(Frame->FovAngle) * 0.5);
	RFX2 = 2.0f * RProjZ / Frame->FX;
	RFY2 = 2.0f * RProjZ * Aspect / Frame->FY;

	// The scene buffers hold the frame top row first (see the shot's
	// readback), so a frame's top-down Y is the GL viewport's own: a view in
	// a window (a security camera's) lands where the Vulkan device puts it.
	SceneViewport = {};
	SceneViewport.X = (float)Frame->XB;
	SceneViewport.Y = (float)Frame->YB;
	SceneViewport.Width = (float)Frame->X;
	SceneViewport.Height = (float)Frame->Y;
	SceneViewport.MinDepth = 0.1f;
	SceneViewport.MaxDepth = 1.0f;

	SceneConstants.ObjectToProjection = PolygonShift(Frame) * mat4::frustum(-RProjZ, RProjZ, -Aspect * RProjZ, Aspect * RProjZ, 1.0f, 32768.0f, handedness::left, clipzrange::negative_positive_w);

	// TBD; do this or do like UE1 does and do the transform on the CPU?
	// maybe optionally do one or the other? transform on CPU can be super slow --Xaleros
	SceneConstants.ObjectToProjection = SceneConstants.ObjectToProjection * Frame->WorldToView * Frame->ObjectToWorld;

	SceneConstants.ObjectToView = Frame->WorldToView * Frame->ObjectToWorld;
	SceneConstants.NearClip = Frame->NearClip;

	// A mirror's frame is clipped at the mirror's plane, its NearClip, as
	// the Vulkan device clips it -- by a clip distance, or without one by the
	// programs' clip twins; any other frame keeps the default, the clip off,
	// so the main frame is drawn as before. The draws queued before keep
	// the last frame's, their node's.
	bool mirror = Frame->NearClip != vec4(0.0f, 0.0f, 1.0f, -1.0f);
	PushSceneNode(ClipDistance && mirror, ClipDiscard && mirror);
}

// SceneConstants, SceneViewport and the clip given, the node of the draws
// from here on. The node before it is written over where no draw took it (a
// mesh that drew nothing), and kept where the new one is the same.
void GLRenderDevice::PushSceneNode(bool clipDistance, bool clipDiscard)
{
	SceneNodeState node;
	node.Constants = SceneConstants;
	node.Viewport = SceneViewport;
	node.ClipDistance = clipDistance;
	node.ClipDiscard = clipDiscard;

	if (!QueuedNodes.empty())
	{
		size_t last = QueuedNodes.size() - 1;
		bool taken = !QueuedBatches.empty() && QueuedBatches.back().Node == last;
		if (!taken)
		{
			QueuedNodes[last] = node;
			Batch.Node = last;
			return;
		}
		const SceneNodeState& before = QueuedNodes[last];
		if (before.ClipDistance == clipDistance && before.ClipDiscard == clipDiscard &&
			std::memcmp(&before.Constants, &node.Constants, sizeof(GLScenePushConstants)) == 0 &&
			std::memcmp(&before.Viewport, &node.Viewport, sizeof(GLViewport)) == 0)
		{
			Batch.Node = last;
			return;
		}
	}
	QueuedNodes.push_back(node);
	Batch.Node = QueuedNodes.size() - 1;
}

// The post-process passes and the present write no clip distance, which an
// enabled one leaves undefined: each turns it off.
void GLRenderDevice::SetClipDistance(bool on)
{
	if (on == ClipDistanceOn)
		return;
	if (on)
		glEnable(GL_CLIP_DISTANCE0);
	else
		glDisable(GL_CLIP_DISTANCE0);
	ClipDistanceOn = on;
}

void GLRenderDevice::SetBufferData(GLenum target, GLenum usage, GLBuffer* buffer, const void* data, size_t size)
{
	glBindBuffer(target, buffer->Handle);
	glBufferData(target, size, data, usage);
}

void GLRenderDevice::SetBlendState(GLBlendState* blendState, const float* blendConstants)
{
	// Every framebuffer drawn into has the one colour attachment
	const GLBlendDesc::Target& target = blendState->desc.RenderTarget[0];
	GLboolean maskValue = target.RenderTargetWriteMask ? GL_TRUE : GL_FALSE;
	glColorMask(maskValue, maskValue, maskValue, maskValue);
	if (target.BlendEnable)
	{
		glEnable(GL_BLEND);
		glBlendEquationSeparate(target.BlendOp, target.BlendOpAlpha);
		glBlendFuncSeparate(target.SrcBlend, target.DestBlend, target.SrcBlendAlpha, target.DestBlendAlpha);
	}
	else
	{
		glDisable(GL_BLEND);
	}

	if (blendConstants)
		glBlendColor(blendConstants[0], blendConstants[1], blendConstants[2], blendConstants[3]);
}

void GLRenderDevice::SetDepthStencilState(GLDepthStencilState* depthStencilState)
{
	if (depthStencilState->desc.DepthEnable)
		glEnable(GL_DEPTH_TEST);
	else
		glDisable(GL_DEPTH_TEST);

	glDepthFunc(depthStencilState->desc.DepthFunc);
	glDepthMask(depthStencilState->desc.DepthWriteMask ? GL_TRUE : GL_FALSE);
}

void GLRenderDevice::SetRasterizerState(GLRasterizerState* rasterizerState)
{
	if (rasterizerState->desc.CullEnable)
		glEnable(GL_CULL_FACE);
	else
		glDisable(GL_CULL_FACE);

	glFrontFace(rasterizerState->desc.FrontCounterClockwise ? GL_CCW : GL_CW);

	// GL_DEPTH_CLAMP and GL_MULTISAMPLE are desktop GL only (GL_INVALID_ENUM
	// on ES); ES always rasterizes the samples its target carries, and clips
	// at the near and far planes. DepthClipEnable is D3D11's: on, the scene's,
	// clipping there as ES does; off, a post pass's, the depth clamped.
	if (!IsGLES)
	{
		if (rasterizerState->desc.DepthClipEnable)
			glDisable(GL_DEPTH_CLAMP);
		else
			glEnable(GL_DEPTH_CLAMP);

		if (rasterizerState->desc.MultisampleEnable)
			glEnable(GL_MULTISAMPLE);
		else
			glDisable(GL_MULTISAMPLE);
	}
}

void GLRenderDevice::SetUniformBuffers(int start, int count, GLBuffer** buffers)
{
	for (int i = 0; i < count; i++)
	{
		glBindBufferBase(GL_UNIFORM_BUFFER, start + i, buffers[i] ? buffers[i]->Handle : 0);
	}
}

void GLRenderDevice::SetTextures(int start, int count, GLTexture** textures)
{
	for (int i = 0; i < count; i++)
	{
		glActiveTexture(GL_TEXTURE0 + start + i);
		glBindTexture(GL_TEXTURE_2D, textures[i] ? textures[i]->Handle : 0);
	}
	glActiveTexture(GL_TEXTURE0);
}

void GLRenderDevice::SetSamplers(int start, int count, GLSampler** samplers)
{
	for (int i = 0; i < count; i++)
	{
		glBindSampler(start + i, samplers[i] ? samplers[i]->Handle : 0);
	}
}

void GLRenderDevice::SetViewport(const GLViewport& viewport)
{
	glViewport((GLint)std::round(viewport.X), (GLint)std::round(viewport.Y), (GLsizei)std::round(viewport.Width), (GLsizei)std::round(viewport.Height));
	// The f variants: ES has only them, and they are desktop GL 4.2+ core,
	// which the GLSL-4.20 shaders already require.
	glDepthRangef((GLfloat)viewport.MinDepth, (GLfloat)viewport.MaxDepth);
}

void GLRenderDevice::PrecacheTexture(TextureInfo& Info, uint32_t PolyFlags)
{
	PolyFlags = ApplyPrecedenceRules(PolyFlags);
	Textures->GetTexture(&Info, !!(PolyFlags & PF_Masked));
}

void GLRenderDevice::ClearTextureCache()
{
	if (IsLocked)
		DrawBatches(); // the queued draws name the cache's textures
	Textures->ClearCache();
	ForgetDrawState();
}

bool GLRenderDevice::SupportsTextureFormat(TextureFormat Format)
{
	return Uploads->SupportsTextureFormat(Format);
}

void GLRenderDevice::UpdateTextureRect(TextureInfo& Info, int U, int V, int UL, int VL)
{
	Textures->UpdateTextureRect(&Info, U, V, UL, VL);
}

void GLRenderDevice::AddDrawBatch()
{
	if (Batch.SceneIndexStart != SceneIndexPos)
	{
		Batch.SceneIndexEnd = SceneIndexPos;
		Batch.Tex->QueuedIn = QueueSerial;
		Batch.Lightmap->QueuedIn = QueueSerial;
		Batch.Macrotex->QueuedIn = QueueSerial;
		Batch.Detailtex->QueuedIn = QueueSerial;
		QueuedBatches.push_back(Batch);
		Batch.SceneIndexStart = SceneIndexPos;
	}
}

void GLRenderDevice::DrawQueuedWith(const GLCachedTexture* tex)
{
	if (!IsLocked)
		return;
	bool open = Batch.SceneIndexStart != SceneIndexPos &&
		(Batch.Tex == tex || Batch.Lightmap == tex || Batch.Macrotex == tex || Batch.Detailtex == tex);
	if (open || tex->QueuedIn == QueueSerial)
		DrawBatches();
}

void GLRenderDevice::DrawBatches()
{
	if (Exited)
		return; // a frame may still be in flight when the engine tears us down (the intro ends mid-frame)

	AddDrawBatch();

	if (QueuedBatches.empty())
	{
		// Nothing to upload or draw; what the arrays hold no draw names
		ResetVertices();
		return;
	}

	// What the draw code wrote since the queue was last drawn, and the
	// nodes' constants, each into a store of its own
	glBindBuffer(GL_ARRAY_BUFFER, ScenePass.VertexBuffer->Handle);
	glBufferData(GL_ARRAY_BUFFER, GLSceneVertexPos * sizeof(GLSceneVertex), StagingVertices.data(), GL_STREAM_DRAW);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ScenePass.IndexBuffer->Handle);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, SceneIndexPos * sizeof(uint32_t), StagingIndexes.data(), GL_STREAM_DRAW);
	StagingConstants.resize(QueuedNodes.size() * ConstantStride);
	for (size_t i = 0; i < QueuedNodes.size(); i++)
		std::memcpy(StagingConstants.data() + i * ConstantStride, &QueuedNodes[i].Constants, sizeof(GLScenePushConstants));
	glBindBuffer(GL_UNIFORM_BUFFER, ScenePass.ConstantBuffer->Handle);
	glBufferData(GL_UNIFORM_BUFFER, StagingConstants.size(), StagingConstants.data(), GL_STREAM_DRAW);
	Stats.BuffersUsed++;

	DrawState.Node = NoNode; // the constants are in a new store
	for (const DrawBatchEntry& entry : QueuedBatches)
		DrawEntry(entry);
	QueuedBatches.clear();
	QueueSerial++;

	// The node being drawn into goes on, the first of the next queue
	QueuedNodes.front() = QueuedNodes.back();
	QueuedNodes.resize(1);
	Batch.Node = 0;
	DrawState.Node = NoNode;

	ResetVertices();
}

void GLRenderDevice::DrawEntry(const DrawBatchEntry& entry)
{
	size_t icount = entry.SceneIndexEnd - entry.SceneIndexStart;

	GLTexture2D* views[4] =
	{
		entry.Tex->Texture.get(),
		entry.Lightmap->Texture.get(),
		entry.Macrotex->Texture.get(),
		entry.Detailtex->Texture.get()
	};

	entry.Lightmap->DrawnFrame = FrameSerial;
	entry.Lightmap->Drawn = true;

	GLSampler* samplers[4] =
	{
		ScenePass.Samplers[entry.TexSamplerMode].get(),
		ScenePass.Samplers[0].get(),
		ScenePass.Samplers[entry.MacrotexSamplerMode].get(),
		ScenePass.Samplers[entry.DetailtexSamplerMode].get()
	};

	// Only the state that differs from the last draw's (DrawState)
	bool all = !DrawState.Valid;

	// Its node's constants and clip, and the node's viewport at the
	// pipeline's depths
	const SceneNodeState& node = QueuedNodes[entry.Node];
	if (all || DrawState.Node != entry.Node)
	{
		glBindBufferRange(GL_UNIFORM_BUFFER, 0, ScenePass.ConstantBuffer->Handle, (GLintptr)(entry.Node * ConstantStride), sizeof(GLScenePushConstants));
		SetClipDistance(node.ClipDistance);
		ClipDiscardOn = node.ClipDiscard;
		DrawState.Node = entry.Node;
	}
	GLViewport viewport = node.Viewport;
	viewport.MinDepth = entry.Pipeline->MinDepth;
	viewport.MaxDepth = entry.Pipeline->MaxDepth;
	if (all || std::memcmp(&DrawState.Viewport, &viewport, sizeof(GLViewport)) != 0)
	{
		SetViewport(viewport);
		DrawState.Viewport = viewport;
	}

	GLuint program = entry.Pipeline->ShaderProgram->Handle;
	if (ClipDiscardOn)
		program = entry.Pipeline->ShaderProgram == ScenePass.ShaderProgramAlphaTest.get() ? ScenePass.ClipShaderProgramAlphaTest->Handle : ScenePass.ClipShaderProgram->Handle;
	if (all || DrawState.Program != program)
	{
		glUseProgram(program);
		DrawState.Program = program;
	}
	for (int i = 0; i < 4; i++)
	{
		GLuint sampler = samplers[i] ? samplers[i]->Handle : 0;
		if (all || DrawState.Samplers[i] != sampler)
		{
			glBindSampler(i, sampler);
			DrawState.Samplers[i] = sampler;
		}
	}
	// From the last unit to the first, so that unit 0 is left active
	bool otherUnitActive = false;
	for (int i = 3; i >= 0; i--)
	{
		GLuint texture = views[i] ? views[i]->Handle : 0;
		if (all || DrawState.Textures[i] != texture)
		{
			glActiveTexture(GL_TEXTURE0 + i);
			glBindTexture(GL_TEXTURE_2D, texture);
			DrawState.Textures[i] = texture;
			otherUnitActive = i != 0;
		}
	}
	if (otherUnitActive)
		glActiveTexture(GL_TEXTURE0);
	GLBlendState* blend = entry.Pipeline->BlendState.get();
	if (all || DrawState.Blend != blend)
	{
		SetBlendState(blend);
		DrawState.Blend = blend;
	}
	if (all || std::memcmp(DrawState.BlendConstants, entry.BlendConstants, sizeof(DrawState.BlendConstants)) != 0)
	{
		glBlendColor(entry.BlendConstants[0], entry.BlendConstants[1], entry.BlendConstants[2], entry.BlendConstants[3]);
		std::memcpy(DrawState.BlendConstants, entry.BlendConstants, sizeof(DrawState.BlendConstants));
	}
	GLDepthStencilState* depthStencil = entry.Pipeline->DepthStencilState.get();
	if (all || DrawState.DepthStencil != depthStencil)
	{
		SetDepthStencilState(depthStencil);
		DrawState.DepthStencil = depthStencil;
	}
	float depthBias = entry.Pipeline->DepthBias;
	if (all || DrawState.DepthBias != depthBias)
	{
		if (depthBias != 0.0f)
		{
			glEnable(GL_POLYGON_OFFSET_FILL);
			glPolygonOffset(depthBias, depthBias);
		}
		else
		{
			glDisable(GL_POLYGON_OFFSET_FILL);
		}
		DrawState.DepthBias = depthBias;
	}
	DrawState.Valid = true;

	glDrawElements(entry.Pipeline->PrimitiveTopology, (GLsizei)icount, GL_UNSIGNED_INT, (void*)(entry.SceneIndexStart * sizeof(uint32_t)));
	Stats.DrawCalls++;
}

void GLRenderDevice::SetDebugName(GLenum type, GLuint handle, const char* name)
{
	// Note: only exists in OpenGL 4.3 or if GL_KHR_debug extension is reported
	if (UseDebugLayer && glObjectLabel)
	{
		// OpenGL sucks!
		GLint maxlength = 0;
		glGetIntegerv(GL_MAX_LABEL_LENGTH, &maxlength);
		glObjectLabel(type, handle, (GLsizei)std::min((GLint)strlen(name), maxlength), name);
	}
}

std::shared_ptr<GLBlendState> GLRenderDevice::CreateBlendState(const GLBlendDesc& desc)
{
	return std::make_shared<GLBlendState>(desc);
}

std::shared_ptr<GLRasterizerState> GLRenderDevice::CreateRasterizerState(const GLRasterizerDesc& desc)
{
	return std::make_shared<GLRasterizerState>(desc);
}

std::shared_ptr<GLDepthStencilState> GLRenderDevice::CreateDepthStencilState(const GLDepthStencilDesc& desc)
{
	return std::make_shared<GLDepthStencilState>(desc);
}

std::shared_ptr<GLBuffer> GLRenderDevice::CreateBuffer(GLenum target, GLenum usage, const void* data, size_t size, const char* debugName)
{
	auto buffer = std::make_shared<GLBuffer>();
	glBindBuffer(target, buffer->Handle);
	SetDebugName(buffer, debugName);
	glBufferData(target, size, data, usage);
	ThrowIfGLError((std::string("CreateBuffer failed for ") + debugName).c_str());
	return buffer;
}

std::shared_ptr<GLProgram> GLRenderDevice::CreateProgram(const std::string& programName, std::shared_ptr<GLVertexShader> vertexShader, std::shared_ptr<GLFragmentShader> fragmentShader)
{
	auto program = std::make_shared<GLProgram>();
	SetDebugName(program, programName.c_str());
	glAttachShader(program->Handle, vertexShader->Handle);
	glAttachShader(program->Handle, fragmentShader->Handle);
	glLinkProgram(program->Handle);
	GLint status = GL_FALSE;
	glGetProgramiv(program->Handle, GL_LINK_STATUS, &status);
	if (status == GL_FALSE)
	{
		GLint length = 0;
		glGetProgramiv(program->Handle, GL_INFO_LOG_LENGTH, &length);
		std::string log;
		log.resize(length);
		glGetProgramInfoLog(program->Handle, length, &length, log.data());
		log.resize(length);
		throw std::runtime_error("Could not link program'" + programName + "':" + log);
	}
	return program;
}

std::shared_ptr<GLVertexShader> GLRenderDevice::CreateVertexShader(const std::string& shaderName, const std::string& filename, const std::vector<std::string> defines)
{
	auto shader = std::make_shared<GLVertexShader>();
	SetDebugName(shader, shaderName.c_str());
	CompileGlsl(shader.get(), filename, defines, false);
	return shader;
}

std::shared_ptr<GLFragmentShader> GLRenderDevice::CreateFragmentShader(const std::string& shaderName, const std::string& filename, const std::vector<std::string> defines)
{
	auto shader = std::make_shared<GLFragmentShader>();
	SetDebugName(shader, shaderName.c_str());
	CompileGlsl(shader.get(), filename, defines, true);
	return shader;
}

void GLRenderDevice::CompileGlsl(GLShader* shader, const std::string& filename, const std::vector<std::string> defines, bool isFragmentShader)
{
	std::string code;
	if (IsGLES)
	{
		// GLSL ES 3.10: the shader sources bind their samplers with
		// layout(binding = N) and place their stages' inputs and outputs by
		// layout(location = N), which 3.10 has and 3.00 has not, and need
		// nothing of 3.20's, so an ES 3.1 GPU draws them; a 3.2 driver takes
		// them as they are. An ES fragment shader has no default float
		// precision, so declare highp. The sources are otherwise the same as
		// the desktop ones -- gl_FragCoord.w is 1/w in ES as well.
		code = "#version 310 es\r\n";
		// An extension's directive comes before any line but the version.
		if (std::find(defines.begin(), defines.end(), "CLIP_DISTANCE") != defines.end())
			code += "#extension GL_EXT_clip_cull_distance : enable\r\n";
		if (isFragmentShader)
			code += "precision highp float;\r\nprecision highp int;\r\nprecision highp sampler2D;\r\n";
	}
	else
	{
		code = "#version 420\r\n";
	}
	for (const std::string& define : defines)
	{
		code += "#define ";
		code += define;
		code += "\r\n";
	}
	code += "#line 1\r\n";
	code += GLFileResource::readAllText(filename);

	GLchar* source = (GLchar*)code.data();
	GLint length = (GLint)code.size();
	glShaderSource(shader->Handle, 1, &source, &length);
	glCompileShader(shader->Handle);

	GLint status = GL_FALSE;
	glGetShaderiv(shader->Handle, GL_COMPILE_STATUS, &status);
	if (status == GL_FALSE)
	{
		GLint length = 0;
		glGetShaderiv(shader->Handle, GL_INFO_LOG_LENGTH, &length);
		std::string log;
		log.resize(length);
		glGetShaderInfoLog(shader->Handle, length, &length, log.data());
		log.resize(length);
		throw std::runtime_error("Could not compile shader '" + filename + "':" + log);
	}
}

RenderDevice::FrameDrawStats GLRenderDevice::GetFrameStats() const
{
	FrameDrawStats stats;
	stats.Surfaces = Stats.ComplexSurfaces;
	stats.Polygons = Stats.GouraudPolygons;
	stats.Tiles = Stats.Tiles;
	stats.Flushes = Stats.DrawCalls;
	stats.SurfaceTime = DrawTimes.Surfaces;
	stats.PolygonTime = DrawTimes.Polygons;
	stats.TileTime = DrawTimes.Tiles;
	Textures->AddPoolStats(stats.Pools);
	return stats;
}
