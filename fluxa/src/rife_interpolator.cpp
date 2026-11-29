// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <fluxa/rife_interpolator.h>

#include "gpu.h"
#include "rife.h"

#include <mutex>

namespace fluxa {

namespace {
// ncnn's GPU instance is process-wide: create it for the first interpolator, destroy it with the last.
std::mutex gpu_mutex;
int gpu_users = 0;
}

struct RifeInterpolator::Impl
{
	std::unique_ptr<RIFE> rife;
	bool counted_gpu_user = false;
};

RifeInterpolator::RifeInterpolator()
	: impl(new Impl)
{
}

RifeInterpolator::~RifeInterpolator()
{
	impl->rife.reset(); // must go before the GPU instance
	if (impl->counted_gpu_user) {
		std::lock_guard<std::mutex> lock(gpu_mutex);
		if (--gpu_users == 0)
			ncnn::destroy_gpu_instance();
	}
}

bool RifeInterpolator::init(const std::wstring &model_dir, int gpu_index)
{
	if (impl->rife)
		return true;

	{
		std::lock_guard<std::mutex> lock(gpu_mutex);
		if (gpu_users == 0 && ncnn::create_gpu_instance() != 0)
			return false;
		++gpu_users;
		impl->counted_gpu_user = true;
	}

	if (ncnn::get_gpu_count() == 0)
		return false;
	const int gpu = gpu_index >= 0 ? gpu_index : ncnn::get_default_gpu_index();

	// Flags: no TTA, no UHD mode, 1 thread, RIFE v4 model family.
	std::unique_ptr<RIFE> rife(new RIFE(gpu, false, false, false, 1, false, true));
	if (rife->load(model_dir) != 0)
		return false;
	impl->rife = std::move(rife);
	return true;
}

bool RifeInterpolator::ready() const
{
	return impl->rife != nullptr;
}

bool RifeInterpolator::interpolate(const uint8_t *a, const uint8_t *b, int w, int h, float timestep, uint8_t *out)
{
	if (!impl->rife)
		return false;
	// Wrap the caller's memory without copying. RIFE only reads a and b and writes w*h*3 bytes to out.
	const ncnn::Mat in0(w, h, const_cast<uint8_t *>(a), (size_t)3, 3);
	const ncnn::Mat in1(w, h, const_cast<uint8_t *>(b), (size_t)3, 3);
	ncnn::Mat result(w, h, out, (size_t)3, 3);
	return impl->rife->process(in0, in1, timestep, result) == 0;
}

} // namespace fluxa
