// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa: RIFE frame interpolation (ncnn on Vulkan). The ncnn/RIFE headers stay hidden behind this
// small interface so the rest of Fluxa never includes them.
//
// M2b (CPU path): input and output are plain memory buffers; the GPU copies happen inside.

#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace fluxa {

class RifeInterpolator
{
public:
	RifeInterpolator();
	~RifeInterpolator();
	RifeInterpolator(const RifeInterpolator &) = delete;
	RifeInterpolator &operator=(const RifeInterpolator &) = delete;

	// model_dir: folder that holds flownet.param / flownet.bin of a RIFE v4.x model.
	// gpu_index < 0 picks ncnn's default GPU. Returns false if no Vulkan GPU or model is unusable.
	bool init(const std::wstring &model_dir, int gpu_index = -1);
	bool ready() const;

	// Builds the picture halfway (timestep 0.5) or at another point between a and b.
	// a, b, out: tightly packed BGR24 (3 bytes per pixel, w*h*3 bytes, no row padding).
	// This is the byte order RIFE uses on Windows. Returns false on failure.
	bool interpolate(const uint8_t *a, const uint8_t *b, int w, int h, float timestep, uint8_t *out);

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};

} // namespace fluxa
