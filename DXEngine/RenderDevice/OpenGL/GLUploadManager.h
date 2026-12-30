#pragma once

#include "GLTextureUploader.h"

class GLRenderDevice;
class GLCachedTexture;
struct TextureInfo;

class GLUploadManager
{
public:
	GLUploadManager(GLRenderDevice* renderer);
	~GLUploadManager();

	bool SupportsTextureFormat(TextureFormat Format) const;

	void UploadTexture(GLCachedTexture* tex, const TextureInfo& Info, bool masked);
	void UploadTextureRect(GLCachedTexture* tex, const TextureInfo& Info, int x, int y, int w, int h, bool masked);

	void SubmitUploads();

	void UploadWhite(GLTexture2D* image);

private:
	void SendPageRect(GLCachedTexture* tex, const TextureInfo& Info, GLTextureUploader* uploader, int x, int y, int w, int h, bool masked);
	void TakeIdleImage(GLCachedTexture* tex, const TextureInfo& Info, GLTextureUploader* uploader, bool masked);
	void SendRect(GLTexture2D* image, const TextureInfo& Info, GLTextureUploader* uploader, int x, int y, int w, int h, bool masked);
	void UploadData(GLTexture2D* image, const TextureInfo& Info, bool masked, GLTextureUploader* uploader, int width, int height);

	uint8_t* GetUploadBuffer(size_t size);

	// The images a page that changes goes round, and its side from which it does
	enum { PageImages = 3, PageSide = 1024 };

	// Slow writes in a row into a page just drawn with, and the count from
	// which the driver is taken for one that copies
	enum { CopyingWrites = 8 };
	int SlowWrites = 0;

	GLRenderDevice* renderer = nullptr;
	std::vector<uint32_t> UploadBuffer;
	// The driver's largest side (GL_MAX_TEXTURE_SIZE)
	int MaxTextureSize = 16384;
};
