
#include "Precomp.h"
#include "FileResource.h"

// I probably should find a less brain dead way of doing this. :)

std::string FileResource::readAllText(const std::string& filename)
{
	if (filename == "shaders/Scene.vert")
	{
		return R"(
			layout(push_constant) uniform ScenePushConstants
			{
				mat4 objectToProjection;
				vec4 nearClip;
			};

			#if defined(XENOS) && (defined(CLIP_DISCARD) || defined(BINDLESS_TEXTURES))
			// vulkan4xenon has clip distances and no bindless textures: the
			// discard's plane, and the binds' attribute, are the desktop's alone
			#error "XENOS with CLIP_DISCARD or BINDLESS_TEXTURES"
			#endif
			#if defined(XENOS)
			// vulkan4xenon takes no integer vertex formats: the flags a float (SceneVertex)
			layout(location = 0) in float aFlags;
			#else
			layout(location = 0) in uint aFlags;
			#endif
			layout(location = 1) in vec3 aPosition;
			layout(location = 2) in vec2 aTexCoord;
			layout(location = 3) in vec2 aTexCoord2;
			layout(location = 4) in vec2 aTexCoord3;
			layout(location = 5) in vec2 aTexCoord4;
			layout(location = 6) in vec4 aColor;
			#if !defined(XENOS)
			layout(location = 7) in ivec4 aTextureBinds;
			#endif

			#if defined(XENOS)
			// Xenos's shaders convert no float to an integer: the flags stay a
			// float, their bits tested by float maths (Scene.frag's FLAG_SET)
			layout(location = 0) flat out float flags;
			#else
			layout(location = 0) flat out uint flags;
			#endif
			layout(location = 1) out vec2 texCoord;
			layout(location = 2) out vec2 texCoord2;
			layout(location = 3) out vec2 texCoord3;
			layout(location = 4) out vec2 texCoord4;
			layout(location = 5) out vec4 color;
			#if !defined(XENOS)
			layout(location = 7) flat out ivec4 textureBinds;
			#else
			// The view's depth, which Xenos's pixel shaders cannot read from
			// gl_FragCoord.w (Scene.frag's PIXEL_DEPTH)
			layout(location = 9) out float viewDepth;
			#endif
			#if defined(CLIP_DISCARD)
			layout(location = 8) out float clipDistance;
			#endif

			void main()
			{
				#if defined(XENOS)
				// Xenos's shaders read no output back: the position kept for viewDepth
				vec4 position = objectToProjection * vec4(aPosition, 1.0);
				gl_Position = position;
				#else
				gl_Position = objectToProjection * vec4(aPosition, 1.0);
				#endif
				#if defined(CLIP_DISCARD)
				// A device without shaderClipDistance: the fragment discards
				clipDistance = dot(nearClip, vec4(aPosition, 1.0));
				#elif defined(XENOS) && !defined(NO_CLIP)
				// Xenos's user clip plane, in clip space (VulkanRenderDevice's
				// SetSceneNode puts nearClip there): dot(gl_Position, plane) alone
				gl_ClipDistance[0] = dot(gl_Position, nearClip);
				#elif !defined(NO_CLIP)
				gl_ClipDistance[0] = dot(nearClip, vec4(aPosition, 1.0));
				#endif
				flags = aFlags;
				texCoord = aTexCoord;
				texCoord2 = aTexCoord2;
				texCoord3 = aTexCoord3;
				texCoord4 = aTexCoord4;
				color = aColor;
				#if !defined(XENOS)
				textureBinds = aTextureBinds;
				#else
				viewDepth = position.w;
				#endif
			}
		)";
	}
	else if (filename == "shaders/Scene.frag")
	{
		return R"(
			#if defined(BINDLESS_TEXTURES)
			layout(binding = 0) uniform sampler2D textures[];
			#else
			layout(binding = 0) uniform sampler2D texSurface;
			layout(binding = 1) uniform sampler2D texMacro;
			layout(binding = 2) uniform sampler2D texDetail;
			layout(binding = 3) uniform sampler2D texLightmap;
			#endif

			#if defined(XENOS)
			// A flag's bit by float maths on Xenos, which xost interpolates, flat
			// or not: the three corners' one value comes within a rounding of
			// itself, which the half before the floor takes back
			layout(location = 0) flat in float flags;
			#define FLAG_SET(bit) (mod(floor((flags + 0.5) * (1.0 / float(bit))), 2.0) >= 1.0)
			#else
			layout(location = 0) flat in uint flags;
			#define FLAG_SET(bit) ((flags & (bit)) != 0)
			#endif
			// At the pixel's centre, multisampled or not (docs/ENGINE.md, the
			// Vulkan device): at a covered sample (centroid), a pixel two
			// triangles share, as along a tile's diagonal, took skewed
			// derivatives on RADV, whose anisotropic filter then blended a
			// point-sampled glyph's texels with its colour 0 into dark ones
			layout(location = 1) in vec2 texCoord;
			layout(location = 2) in vec2 texCoord2;
			layout(location = 3) in vec2 texCoord3;
			layout(location = 4) in vec2 texCoord4;
			layout(location = 5) in vec4 color;
			#if defined(BINDLESS_TEXTURES)
			layout(location = 7) flat in ivec4 textureBinds;
			#endif
			#if defined(CLIP_DISCARD)
			layout(location = 8) in float clipDistance;
			#endif
			// The view's depth at the pixel: Xenos's pixel shaders read no
			// gl_FragCoord.w, so the vertex shader's w comes interpolated there
			#if defined(XENOS)
			layout(location = 9) in float viewDepth;
			#define PIXEL_DEPTH viewDepth
			#else
			#define PIXEL_DEPTH (1.0 / gl_FragCoord.w)
			#endif

			layout(location = 0) out vec4 outColor;

			vec4 darkClamp(vec4 c)
			{
			#if defined(NO_DARKCLAMP)
				// Deus Ex's D3DDrv draws a texture's colours as they are: 32-bit textures on any display of 24 bits or more
				return c;
			#else
				// Make all textures a little darker as some of the textures (i.e coronas) never become completely black as they should have
				float cutoff = 3.1/255.0;
				return vec4(clamp((c.rgb - cutoff) / (1.0 - cutoff), 0.0, 1.0), c.a);
			#endif
			}

			#if defined(BINDLESS_TEXTURES)
			vec4 textureTex(vec2 uv) { return texture(textures[nonuniformEXT(textureBinds.x)], uv); }
			vec4 textureMacro(vec2 uv) { return texture(textures[nonuniformEXT(textureBinds.y)], uv); }
			vec4 textureDetail(vec2 uv) { return texture(textures[nonuniformEXT(textureBinds.z)], uv); }
			vec4 textureDetailGrad(vec2 uv, vec2 dx, vec2 dy) { return textureGrad(textures[nonuniformEXT(textureBinds.z)], uv, dx, dy); }
			vec4 textureLightmap(vec2 uv) { return texture(textures[nonuniformEXT(textureBinds.w)], uv); }
			#else
			vec4 textureTex(vec2 uv) { return texture(texSurface, uv); }
			vec4 textureMacro(vec2 uv) { return texture(texMacro, uv); }
			vec4 textureDetail(vec2 uv) { return texture(texDetail, uv); }
			vec4 textureDetailGrad(vec2 uv, vec2 dx, vec2 dy) { return textureGrad(texDetail, uv, dx, dy); }
			vec4 textureLightmap(vec2 uv) { return texture(texLightmap, uv); }
			#endif

			#if defined(SPECIALIZED_FLAGS)
			// Xenos's: a variant of the shader for each set of flags a draw
			// takes, fixed as it is compiled (ShaderManager::SceneVariant),
			// what the draw does not use left out. xost runs both arms of every
			// branch whose arm samples a texture, so one shader for all the
			// flags fetched every texture and worked out every path for every
			// pixel: 117 instructions and 11 fetches where a wall with a light
			// map alone takes 8 and 2. DETAIL_BAND_COUNT is how many of the
			// detail's bands the draw's nearest point reaches (VulkanRenderDevice's
			// DrawComplexSurface): a band no pixel is near enough for changes none.
			// The colour is kept in a local to the end, as xost reads no output
			// back where nothing branches.
			void main()
			{
				vec4 c = darkClamp(textureTex(texCoord)) * color;
				#if (SPECIALIZED_FLAGS & 32) != 0
				c.rgb *= 1.5;
				#endif

				#if (SPECIALIZED_FLAGS & 64) != 0
				#define LIGHTMAP_ONE_X 1.0
				#else
				#define LIGHTMAP_ONE_X 2.0
				#endif
				#if (SPECIALIZED_FLAGS & 2) != 0 // Macro texture
				c.rgb = min(c.rgb * darkClamp(textureMacro(texCoord3)).rgb * 2.0, 1.0);
				#define LIGHTMAP_SCALE (LIGHTMAP_ONE_X * 2.0)
				#else
				#define LIGHTMAP_SCALE LIGHTMAP_ONE_X
				#endif

				#if (SPECIALIZED_FLAGS & 1) != 0 // Lightmap
				c.rgb *= clamp(textureLightmap(texCoord2).rgb, 0.0, 1.0) * LIGHTMAP_SCALE;
				#endif

				#if (SPECIALIZED_FLAGS & 4) != 0 && defined(DETAIL_BANDS) // Detail texture, in bands
				float z = PIXEL_DEPTH;
				vec2 detailDx = dFdx(texCoord4);
				vec2 detailDy = dFdy(texCoord4);
				float bound = 380.0;
				float repeat = 1.0;
				for (int band = 0; band < DETAIL_BAND_COUNT; band++)
				{
					if (z < bound)
					{
						float a = min((bound / z - 1.0) * (100.0 / 255.0), 1.0);
						vec3 detailColor = textureDetailGrad(texCoord4 * repeat, detailDx * repeat, detailDy * repeat).rgb;
						c.rgb = min(c.rgb * 2.0 * mix(vec3(0.5), detailColor, a), 1.0);
					}
					bound /= 4.223;
					repeat *= 4.223;
				}
				#elif (SPECIALIZED_FLAGS & 4) != 0 // Detail texture
				float a = clamp(2.0f - PIXEL_DEPTH / 380.0f, 0.0f, 1.0f);
				vec4 detailColor = (textureDetail(texCoord4) - 0.5) * 0.8 + 1.0;
				c.rgb = mix(c.rgb, c.rgb * detailColor.rgb, a);
				#elif (SPECIALIZED_FLAGS & 8) != 0 // Fog map
				vec4 fogcolor = textureDetail(texCoord4);
				c.rgb = fogcolor.rgb + c.rgb * (1.0 - fogcolor.a);
				#elif (SPECIALIZED_FLAGS & 16) != 0 // Fog color
				vec4 fogcolor = vec4(texCoord2, texCoord3);
				c.rgb = fogcolor.rgb + c.rgb * (1.0 - fogcolor.a);
				#endif

				#if defined(ALPHATEST)
				if (c.a <= 127.0 / 255.0) discard;
				#endif

				outColor = clamp(c, 0.0, 1.0);
			}
			#else
			void main()
			{
				#if defined(CLIP_DISCARD)
				// A mirror's frame without clip distances: what lies behind its
				// plane is left out here
				if (clipDistance < 0.0) discard;
				#endif
				float actorXBlending = FLAG_SET(32) ? 1.5 : 1.0;
				float oneXBlending = FLAG_SET(64) ? 1.0 : 2.0;

				outColor = darkClamp(textureTex(texCoord)) * color;
				outColor.rgb *= actorXBlending;

				float lightmapScale = oneXBlending;
				if (FLAG_SET(2)) // Macro texture
				{
					#if defined(MACRO_TWO_PASS)
					// D3DDrv's passes: the macro modulated, twice its colour,
					// into the 8-bit frame; the light map after, doubled
					outColor.rgb = min(outColor.rgb * darkClamp(textureMacro(texCoord3)).rgb * 2.0, 1.0);
					lightmapScale *= 2.0;
					#else
					outColor *= darkClamp(textureMacro(texCoord3));
					#endif
				}

				if (FLAG_SET(1)) // Lightmap
				{
					outColor.rgb *= clamp(textureLightmap(texCoord2).rgb, 0.0, 1.0) * lightmapScale;
				}

				if (FLAG_SET(4)) // Detail texture
				{
					#if defined(DETAIL_BANDS)
					// D3DDrv's three passes, a band each (d3ddrv-dll.md, detail
					// textures): nearer than 380 units, each further bound 4.223
					// times nearer and its grain 4.223 times finer, the detail
					// faded to grey by (bound/z - 1) * 100/255 and modulated in at
					// twice its colour, clamped after each. Faded per pixel; read
					// with the gradients from outside the bands' branches.
					float z = PIXEL_DEPTH;
					vec2 detailDx = dFdx(texCoord4);
					vec2 detailDy = dFdy(texCoord4);
					float bound = 380.0;
					float repeat = 1.0;
					for (int band = 0; band < 3; band++)
					{
						if (z < bound)
						{
							float a = min((bound / z - 1.0) * (100.0 / 255.0), 1.0);
							vec3 detailColor = textureDetailGrad(texCoord4 * repeat, detailDx * repeat, detailDy * repeat).rgb;
							outColor.rgb = min(outColor.rgb * 2.0 * mix(vec3(0.5), detailColor, a), 1.0);
						}
						bound /= 4.223;
						repeat *= 4.223;
					}
					#else
					float fadedistance = 380.0f;
					float a = clamp(2.0f - PIXEL_DEPTH / fadedistance, 0.0f, 1.0f);
					vec4 detailColor = (textureDetail(texCoord4) - 0.5) * 0.8 + 1.0;
					outColor.rgb = mix(outColor.rgb, outColor.rgb * detailColor.rgb, a);
					#endif
				}
				else if (FLAG_SET(8)) // Fog map
				{
					vec4 fogcolor = textureDetail(texCoord4);
					outColor.rgb = fogcolor.rgb + outColor.rgb * (1.0 - fogcolor.a);
				}
				else if (FLAG_SET(16)) // Fog color
				{
					vec4 fogcolor = vec4(texCoord2, texCoord3);
					outColor.rgb = fogcolor.rgb + outColor.rgb * (1.0 - fogcolor.a);
				}

				#if defined(ALPHATEST)
				// D3DDrv's alpha test: kept above 127/255 (ALPHAREF 0x7F,
				// ALPHAFUNC GREATER; D3DDrv.dll 0x1000c83a, 0x1000c84a)
				if (outColor.a <= 127.0 / 255.0) discard;
				#endif

				outColor = clamp(outColor, 0.0, 1.0);
			}
			#endif
		)";
	}
	else if (filename == "shaders/PPStep.vert")
	{
		return R"(
			layout(location = 0) out vec2 texCoord;

			#if !defined(XENOS)
			vec2 positions[6] = vec2[](
				vec2(-1.0, -1.0),
				vec2( 1.0, -1.0),
				vec2(-1.0,  1.0),
				vec2(-1.0,  1.0),
				vec2( 1.0, -1.0),
				vec2( 1.0,  1.0)
			);
			#endif

			void main()
			{
				#if defined(XENOS)
				// Xenos's shaders index no local array at run time: the two
				// triangles' corners, as the array above has them, by the
				// vertex's number
				float i = float(gl_VertexIndex);
				vec4 pos = vec4((i == 1.0 || i >= 4.0) ? 1.0 : -1.0, (i == 2.0 || i == 3.0 || i == 5.0) ? 1.0 : -1.0, 0.0, 1.0);
				#else
				vec4 pos = vec4(positions[gl_VertexIndex], 0.0, 1.0);
				#endif
				gl_Position = pos;
				texCoord = pos.xy * 0.5 + 0.5;
			}
		)";
	}
	else if (filename == "shaders/Present.frag")
	{
		return R"(
			layout(push_constant) uniform PresentPushConstants
			{
				float Contrast;
				float Saturation;
				float Padding; // GammaCorrection kept at 16 bytes
				float HdrScale;
				vec4 GammaCorrection;
			};

			layout(binding = 0) uniform sampler2D texSampler;
			layout(binding = 1) uniform sampler2D texDither;
			layout(location = 0) in vec2 texCoord;
			layout(location = 0) out vec4 outColor;

			vec3 dither(vec3 c)
			{
				#if defined(XENOS)
				// xost queries no texture's size: the dither's, 8x8 (TextureManager)
				vec2 texSize = vec2(8.0, 8.0);
				#else
				vec2 texSize = vec2(textureSize(texDither, 0));
				#endif
				float threshold = texture(texDither, gl_FragCoord.xy / texSize).r;
				return floor(c.rgb * 255.0 + threshold) / 255.0;
			}

			vec3 linearHdr(vec3 c)
			{
				return pow(c, vec3(2.2)) * HdrScale;
			}

			#if defined(GAMMA_MODE_D3D9)

			vec3 gammaCorrect(vec3 c)
			{
				return pow(c, GammaCorrection.xyz);
			}

			#elif defined(GAMMA_MODE_XOPENGL)

			// Returns maximum of first 3 components
			float max3(vec3 v)
			{
				return max(max(v.x, v.y), v.z);
			}
			float max3(vec4 v)
			{
				return max(max(v.x, v.y), v.z);
			}

			// Returns square of argument
			float square_f( float f)
			{
				return f*f;
			}

			vec3 gammaCorrect(vec3 c)
			{
				c = clamp(c, 0.0, 1.0); // XOpenGLDrv doesn't use a half-float scene buffer

				if (GammaCorrection.w > 1.0)
				{
					// Obtains a multiplier required to offset value according to the following
					// formula: ((1 - (2 * value - 1)^2) * 0.25)
					// It has the shape of a parabola with roots in 0,1 and maximum at f(x=0.5)=0.25
					float CCValue = max(max3(c), 0.001);
					float CC = (1.0 - square_f(2.0 * CCValue - 1.0)) * 0.25  * (GammaCorrection.w - 1.0);
					c = clamp( c * ((CCValue+CC) / CCValue), 0.0, 1.0);
				}
				else if (GammaCorrection.w < 1.0)
				{
					// Downscale brightness
					c *= GammaCorrection.w;
				}

				return pow(c, GammaCorrection.xyz);
			}

			#endif

			#if defined(COLOR_CORRECT)
			vec3 colorCorrect(vec3 c)
			{
				float v = dot(c, vec3(0.3, 0.56, 0.14));
				vec3 valgray = mix(vec3(v, v, v), c, Saturation);
				vec3 val = valgray * Contrast - (Contrast - 1.0) * 0.5;
				return max(val, vec3(0.0, 0.0, 0.0));
			}
			#else
			vec3 colorCorrect(vec3 c) { return c; }
			#endif

			void main()
			{
				vec3 color = gammaCorrect(colorCorrect(texture(texSampler, texCoord).rgb));
			#if defined(HDR_MODE)
				outColor = vec4(linearHdr(color), 1.0f);
			#else
				outColor = vec4(dither(color), 1.0f);
			#endif
			}
		)";
	}
	else if (filename == "shaders/BloomExtract.frag")
	{
		return R"(
			layout(push_constant) uniform BloomPushConstants
			{
				float SampleWeights0;
				float SampleWeights1;
				float SampleWeights2;
				float SampleWeights3;
				float SampleWeights4;
				float SampleWeights5;
				float SampleWeights6;
				float SampleWeights7;
			};

			layout(binding = 0) uniform sampler2D texSampler;
			layout(location = 0) in vec2 texCoord;
			layout(location = 0) out vec4 outColor;

			// What of a pixel lies over the threshold, by its brightest
			// channel, eased in over the knee below it: the scene buffer
			// holds no more than 1, so the bloom takes the frame's brightest
			const float Threshold = 0.5;
			const float Knee = 0.1;

			void main()
			{
				vec3 c = texture(texSampler, texCoord).rgb;
				float b = max(c.r, max(c.g, c.b));
				float soft = clamp(b - Threshold + Knee, 0.0, 2.0 * Knee);
				soft = soft * soft / (4.0 * Knee);
				outColor = vec4(c * (max(soft, b - Threshold) / max(b, 0.0001)), 0.0);
			}
		)";
	}
	else if (filename == "shaders/BloomCombine.frag")
	{
		return R"(
			layout(push_constant) uniform BloomPushConstants
			{
				float SampleWeights0;
				float SampleWeights1;
				float SampleWeights2;
				float SampleWeights3;
				float SampleWeights4;
				float SampleWeights5;
				float SampleWeights6;
				float SampleWeights7;
			};

			layout(binding = 0) uniform sampler2D texSampler;
			layout(location = 0) in vec2 texCoord;
			layout(location = 0) out vec4 outColor;

			void main()
			{
				outColor = texture(texSampler, texCoord);
			}
		)";
	}
	else if (filename == "shaders/Blur.frag")
	{
		return R"(
			layout(push_constant) uniform BloomPushConstants
			{
				float SampleWeights0;
				float SampleWeights1;
				float SampleWeights2;
				float SampleWeights3;
				float SampleWeights4;
				float SampleWeights5;
				float SampleWeights6;
				float SampleWeights7;
			};

			layout(binding = 0) uniform sampler2D texSampler;
			layout(location = 0) in vec2 texCoord;
			layout(location = 0) out vec4 outColor;

			#if defined(XENOS)
			// Xenos's shaders take no texel offsets: the step between texels,
			// which BloomStep puts in the eighth weight there
			#define BLUR_AT(dx, dy) texture(texSampler, texCoord + vec2(dx, dy) * SampleWeights7)
			#else
			#define BLUR_AT(dx, dy) textureOffset(texSampler, texCoord, ivec2(dx, dy))
			#endif

			void main()
			{
			#if defined(BLUR_HORIZONTAL)
				outColor =
					BLUR_AT(0, 0) * SampleWeights0 +
					BLUR_AT(1, 0) * SampleWeights1 +
					BLUR_AT(-1, 0) * SampleWeights2 +
					BLUR_AT(2, 0) * SampleWeights3 +
					BLUR_AT(-2, 0) * SampleWeights4 +
					BLUR_AT(3, 0) * SampleWeights5 +
					BLUR_AT(-3, 0) * SampleWeights6;
			#else
				outColor =
					BLUR_AT(0, 0) * SampleWeights0 +
					BLUR_AT(0, 1) * SampleWeights1 +
					BLUR_AT(0, -1) * SampleWeights2 +
					BLUR_AT(0, 2) * SampleWeights3 +
					BLUR_AT(0, -2) * SampleWeights4 +
					BLUR_AT(0, 3) * SampleWeights5 +
					BLUR_AT(0, -3) * SampleWeights6;
			#endif
			}
		)";
	}

	return {};
}
