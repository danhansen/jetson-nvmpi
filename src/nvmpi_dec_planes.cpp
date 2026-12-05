#include "nvmpi_dec_internal.h"
#include "nvmpi_alloc.h"
#include <fcntl.h>
#include <unistd.h>

//Map the colorspace/quantization reported by the decoder on its CAPTURE
//plane to the matching NvBuffer NV12 color format variant (BT.601/709/2020,
//standard vs extended luma range). Used when allocating the CAPTURE-plane
//DMA buffers so the subsequent VIC transform interprets colors correctly.
static bool capture_full_range(const v4l2_format &format)
{
	const auto &pix = format.fmt.pix_mp;
	return pix.quantization == V4L2_QUANTIZATION_FULL_RANGE ||
	       (pix.quantization == V4L2_QUANTIZATION_DEFAULT && pix.colorspace == V4L2_COLORSPACE_JPEG);
}

NvBufferColorFormat getNvColorFormatFromV4l2Format(v4l2_format &format, bool want_10bit)
{
#ifdef WITH_NVUTILS
	//10-bit (P010) output: pick the matching NV12_10LE colorimetry variant.
	//These constants exist only in the NvUtils API, which is why P010 is
	//gated on WITH_NVUTILS at the decoder init layer.
	if (want_10bit)
	{
		switch (format.fmt.pix_mp.colorspace)
		{
			case V4L2_COLORSPACE_REC709:
				return (!capture_full_range(format))
					? NvBufferColorFormat_NV12_10LE_709 : NvBufferColorFormat_NV12_10LE_709_ER;
			case V4L2_COLORSPACE_BT2020:
				return NvBufferColorFormat_NV12_10LE_2020;
			case V4L2_COLORSPACE_SMPTE170M:
			default:
				return (!capture_full_range(format))
					? NvBufferColorFormat_NV12_10LE : NvBufferColorFormat_NV12_10LE_ER;
		}
	}
#else
	(void)want_10bit;
#endif
	NvBufferColorFormat ret_cf = NvBufferColorFormat_NV12;
	switch (format.fmt.pix_mp.colorspace)
	{
		case V4L2_COLORSPACE_SMPTE170M:
			if (!capture_full_range(format))
			{
				// "Decoder colorspace ITU-R BT.601 with standard range luma (16-235)"
				ret_cf = NvBufferColorFormat_NV12;
			}
			else
			{
				//"Decoder colorspace ITU-R BT.601 with extended range luma (0-255)";
				ret_cf = NvBufferColorFormat_NV12_ER;
			}
			break;
		case V4L2_COLORSPACE_REC709:
			if (!capture_full_range(format))
			{
				//"Decoder colorspace ITU-R BT.709 with standard range luma (16-235)";
				ret_cf = NvBufferColorFormat_NV12_709;
			}
			else
			{
				//"Decoder colorspace ITU-R BT.709 with extended range luma (0-255)";
				ret_cf = NvBufferColorFormat_NV12_709_ER;
			}
			break;
		case V4L2_COLORSPACE_BT2020:
			{
				//"Decoder colorspace ITU-R BT.2020";
				ret_cf = NvBufferColorFormat_NV12_2020;
			}
			break;
		default:
			if (!capture_full_range(format))
			{
				//"Decoder colorspace ITU-R BT.601 with standard range luma (16-235)";
				ret_cf = NvBufferColorFormat_NV12;
			}
			else
			{
				//"Decoder colorspace ITU-R BT.601 with extended range luma (0-255)";
				ret_cf = NvBufferColorFormat_NV12_ER;
			}
			break;
	}
	return ret_cf;
}


//Colorimetry (BT.601/709/2020) and luma range of an NV12-family colour format
//(8-bit and, on NvUtils, 10-bit variants); false for anything else.
static bool cf_decompose(NvBufferColorFormat cf, int *matrix, bool *er)
{
	*er = false;
	switch (cf)
	{
		case NvBufferColorFormat_NV12:           *matrix = 601;  return true;
		case NvBufferColorFormat_NV12_ER:        *matrix = 601;  *er = true; return true;
		case NvBufferColorFormat_NV12_709:       *matrix = 709;  return true;
		case NvBufferColorFormat_NV12_709_ER:    *matrix = 709;  *er = true; return true;
		case NvBufferColorFormat_NV12_2020:      *matrix = 2020; return true;
#ifdef WITH_NVUTILS
		case NvBufferColorFormat_NV12_10LE:      *matrix = 601;  return true;
		case NvBufferColorFormat_NV12_10LE_ER:   *matrix = 601;  *er = true; return true;
		case NvBufferColorFormat_NV12_10LE_709:  *matrix = 709;  return true;
		case NvBufferColorFormat_NV12_10LE_709_ER: *matrix = 709; *er = true; return true;
		case NvBufferColorFormat_NV12_10LE_2020: *matrix = 2020; return true;
#endif
#if defined(WITH_NVUTILS) && defined(NVMPI_HAS_P012_CAPTURE)
		case NVBUF_COLOR_FORMAT_NV12_12LE:        *matrix = 601; return true;
		case NVBUF_COLOR_FORMAT_NV12_12LE_ER:     *matrix = 601; *er = true; return true;
		case NVBUF_COLOR_FORMAT_NV12_12LE_709:    *matrix = 709; return true;
		case NVBUF_COLOR_FORMAT_NV12_12LE_709_ER: *matrix = 709; *er = true; return true;
		case NVBUF_COLOR_FORMAT_NV12_12LE_2020:   *matrix = 2020; return true;
#endif
		default: return false;
	}
}


//Pick the destination format of the VIC copy: layout from the requested
//output (NV12, planar YUV420, P010), colorimetry and range from the CAPTURE
//surface. A destination that differs in either makes NvBufSurfTransform
//run a matrix/range conversion instead of a copy (#163). BT.2020 has no
//extended-range variant. An unknown capture format falls back to BT.601
//limited, the previous behaviour.
NvBufferColorFormat nvmpi_dec_dest_format(NvBufferColorFormat capture_cf, nvPixFormat out)
{
	int m = 601;
	bool er = false;
	if (!cf_decompose(capture_cf, &m, &er))
	{
		m = 601;
		er = false;
	}
#if defined(WITH_NVUTILS) && defined(NVMPI_HAS_P012_CAPTURE)
	if (out == NV_PIX_P012)
		return m == 709 ? (er ? NVBUF_COLOR_FORMAT_NV12_12LE_709_ER : NVBUF_COLOR_FORMAT_NV12_12LE_709)
		     : m == 2020 ? NVBUF_COLOR_FORMAT_NV12_12LE_2020
		     : (er ? NVBUF_COLOR_FORMAT_NV12_12LE_ER : NVBUF_COLOR_FORMAT_NV12_12LE);
#endif
#ifdef WITH_NVUTILS
	if (out == NV_PIX_P010)
		return m == 709 ? (er ? NvBufferColorFormat_NV12_10LE_709_ER : NvBufferColorFormat_NV12_10LE_709)
		     : m == 2020 ? NvBufferColorFormat_NV12_10LE_2020
		     : (er ? NvBufferColorFormat_NV12_10LE_ER : NvBufferColorFormat_NV12_10LE);
#endif
	if (out == NV_PIX_NV12)
		return m == 709 ? (er ? NvBufferColorFormat_NV12_709_ER : NvBufferColorFormat_NV12_709)
		     : m == 2020 ? NvBufferColorFormat_NV12_2020
		     : (er ? NvBufferColorFormat_NV12_ER : NvBufferColorFormat_NV12);
	return m == 709 ? (er ? NvBufferColorFormat_YUV420_709_ER : NvBufferColorFormat_YUV420_709)
	     : m == 2020 ? NvBufferColorFormat_YUV420_2020
	     : (er ? NvBufferColorFormat_YUV420_ER : NvBufferColorFormat_YUV420);
}

#if defined(WITH_NVUTILS) && defined(NVMPI_HAS_P012_CAPTURE)
static bool validP012Surface(const NvBufSurfaceParams &s, NvBufferColorFormat expected,
                             uint32_t width, uint32_t height)
{
	const auto &p = s.planeParams;
	if (!width || !height || s.width < width || s.height < height ||
	    s.colorFormat != expected || p.num_planes != 2)
		return false;
	for (unsigned i = 0; i < 2; ++i) {
		const uint32_t sample = i ? 4 : 2;
		const uint64_t row = uint64_t(p.width[i]) * sample;
		if (p.bytesPerPix[i] != sample || p.width[i] < width || p.height[i] < height ||
		    row > p.pitch[i] || uint64_t(p.height[i] - 1) * p.pitch[i] + row > p.psize[i] ||
		    (s.dataSize && uint64_t(p.offset[i]) + p.psize[i] > s.dataSize))
			return false;
		width = width / 2 + width % 2;
		height = height / 2 + height % 2;
	}
	return true;
}

// The driver advertises PM12 but the MMAPI sample's setCapturePlaneFormat
// does not accept it. Use its negotiated capture layout and driver-owned
// storage, as NVIDIA's GStreamer decoder does. No DMA extents are guessed.
bool nvmpi_dec_ctx::initP012Capture(const v4l2_format &format)
{
	auto &plane = dec->capture_plane;
	const auto &pix = format.fmt.pix_mp;
	int32_t minimum = 0;

	if (pix.num_planes != 2 || !pix.width || !pix.height ||
	    dec->getMinimumCapturePlaneBuffers(minimum) < 0 || minimum <= 0 || minimum > MAX_BUFFERS - 5)
		return false;

	NvBuffer::NvBufferPlaneFormat formats[2]{};
	for (unsigned p = 0; p < 2; ++p) {
		formats[p].stride = pix.plane_fmt[p].bytesperline;
		formats[p].sizeimage = pix.plane_fmt[p].sizeimage;
	}
	plane.setBufferPlaneFormat(2, formats);
	driver_capture = true;
	numberCaptureBuffers = minimum + 5;
	if (plane.reqbufs(V4L2_MEMORY_MMAP, numberCaptureBuffers) < 0) return false;
	unsigned count = plane.getNumBuffers();
	if (count < (unsigned)minimum || count > (unsigned)numberCaptureBuffers) return false;
	numberCaptureBuffers = count;
	for (unsigned i = 0; i < count; ++i)
		if (plane.queryBuffer(i) < 0) return false;

	// A single exported fd describes the complete semiplanar NvBufSurface.
	// exportBuffer loops over the configured plane count. The NvBuffers keep
	// their original two-plane format throughout this setup-only operation.
	plane.setBufferPlaneFormat(1, formats);
	bool exported = true;
	for (unsigned i = 0; i < count; ++i) {
		if (plane.exportBuffer(i) < 0) { exported = false; break; }
		const int fd = plane.getNthBuffer(i)->planes[0].fd;
		dmaBufferFileDescriptor[i] = fd;
		if (fd < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 ||
		    NvBufSurfaceFromFd(fd, (void**)&dmaBufferSurface[i]) != 0 || !dmaBufferSurface[i] ||
		    dmaBufferSurface[i]->batchSize != 1 || !dmaBufferSurface[i]->surfaceList) { exported = false; break; }
		const auto &s = dmaBufferSurface[i]->surfaceList[0];
		const auto &p = s.planeParams;
		if (i == 0)
			NVMPI_LOG(NVMPI_LOG_DEBUG, "PM12 negotiated %ux%u, visible %ux%u, surface %ux%u format %u, planes %u (%ux%u pitch %u; %ux%u pitch %u)",
			          pix.width,pix.height,coded_width,coded_height,s.width,s.height,s.colorFormat,p.num_planes,
			          p.width[0],p.height[0],p.pitch[0],p.width[1],p.height[1],p.pitch[1]);
		// The decoder allocates the coded padding itself. Verify the visible
		// rectangle VIC reads against the actual exported surface.
		// The decoder can export an unqualified P012 surface even when the
		// stream specifies another matrix or range. Use the actual memory
		// format for VIC so a native copy does not remap sample values.
		if (i == 0)
			capture_cf = s.colorFormat;
		if (nvmpi_dec_dest_format(capture_cf, NV_PIX_P012) != capture_cf ||
		    !validP012Surface(s, capture_cf, coded_width, coded_height)) {
			exported = false;
			break;
		}
	}
	plane.setBufferPlaneFormat(2, formats);
	if (!exported) return false;
	return startCaptureQueue();
}
#endif

bool nvmpi_dec_ctx::startCaptureQueue()
{
	if (driver_capture)
		return requeueDecoderCapturePlane() == 0 && dec->capture_plane.setStreamStatus(true) == 0;
	return dec->capture_plane.setStreamStatus(true) == 0 && requeueDecoderCapturePlane() == 0;
}

//(Re)initialize the decoder CAPTURE plane after a resolution-change event:
//set the negotiated plane format, allocate numberCaptureBuffers block-linear
//NV12 DMA buffers sized to the coded resolution, REQBUFS them as
//V4L2_MEMORY_DMABUF, start streaming and enqueue every buffer so the
//decoder can start writing. Called from the capture thread only.
bool nvmpi_dec_ctx::initDecoderCapturePlane(v4l2_format &format)
{
	int ret=0;
	int32_t minimumDecoderCaptureBuffers;
	NvBufferCreateParams cParams;
	memset(&cParams, 0, sizeof(cParams));

	const auto announced = format.fmt.pix_mp;
	capture_full_range_flag = capture_full_range(format);
#if defined(WITH_NVUTILS) && defined(NVMPI_HAS_P012_CAPTURE)
	if (announced.pixelformat == V4L2_PIX_FMT_P012M)
		return initP012Capture(format);
#endif
	ret=dec->setCapturePlaneFormat(format.fmt.pix_mp.pixelformat,format.fmt.pix_mp.width,format.fmt.pix_mp.height);
	if (ret < 0) return false;

	ret = dec->getMinimumCapturePlaneBuffers(minimumDecoderCaptureBuffers);
	if (ret < 0 || minimumDecoderCaptureBuffers <= 0 || minimumDecoderCaptureBuffers > MAX_BUFFERS - 5) return false;

	// S_FMT can adjust its arguments. Read the accepted layout back before
	// sizing imported surfaces; crop describes visible pixels, not DMA extents.
	if (dec->capture_plane.getFormat(format) < 0 ||
	    format.fmt.pix_mp.pixelformat != announced.pixelformat ||
	    format.fmt.pix_mp.num_planes != announced.num_planes ||
	    format.fmt.pix_mp.width != announced.width || format.fmt.pix_mp.height != announced.height ||
	    !announced.width || !announced.height)
		return false;
	/* Request (min + extra) buffers, export and map buffers. */
	numberCaptureBuffers = minimumDecoderCaptureBuffers + 5;

	//Block-linear layout matches what the hw decoder writes natively; the
	//buffers are converted to pitch-linear later by the VIC transform.
	const auto &pix = format.fmt.pix_mp;
	v4l2_format color_format = format;
	color_format.fmt.pix_mp = announced;
	capture_cf = getNvColorFormatFromV4l2Format(color_format, false); // range and matrix for VIC output
	const bool full = capture_full_range(color_format);
	if (full && announced.colorspace == V4L2_COLORSPACE_BT2020) { numberCaptureBuffers = 0; return false; }
	switch (pix.pixelformat) {
	case V4L2_PIX_FMT_NV12M:
		cParams.colorFormat = capture_cf; break;
#ifdef WITH_NVUTILS
	case V4L2_PIX_FMT_P010M:
		cParams.colorFormat = getNvColorFormatFromV4l2Format(color_format, true); break;
	case V4L2_PIX_FMT_NV24M:
		if (announced.colorspace == V4L2_COLORSPACE_BT2020) { numberCaptureBuffers = 0; return false; }
		cParams.colorFormat = announced.colorspace == V4L2_COLORSPACE_REC709 ?
			(full ? NVBUF_COLOR_FORMAT_NV24_709_ER : NVBUF_COLOR_FORMAT_NV24_709) :
			(full ? NVBUF_COLOR_FORMAT_NV24_ER : NVBUF_COLOR_FORMAT_NV24); break;
	case V4L2_PIX_FMT_NV24_10LE:
		if (full && announced.colorspace != V4L2_COLORSPACE_REC709) { numberCaptureBuffers = 0; return false; }
		cParams.colorFormat = announced.colorspace == V4L2_COLORSPACE_REC709 ?
			(full ? NVBUF_COLOR_FORMAT_NV24_10LE_709_ER : NVBUF_COLOR_FORMAT_NV24_10LE_709) :
			announced.colorspace == V4L2_COLORSPACE_BT2020 ? NVBUF_COLOR_FORMAT_NV24_10LE_2020 : NVBUF_COLOR_FORMAT_NV24_10LE; break;
	case V4L2_PIX_FMT_YUV420M:
		cParams.colorFormat = nvmpi_dec_dest_format(capture_cf, NV_PIX_YUV420); break;
	case V4L2_PIX_FMT_YUV422M:
		if (full || announced.colorspace == V4L2_COLORSPACE_REC709 || announced.colorspace == V4L2_COLORSPACE_BT2020) { numberCaptureBuffers = 0; return false; }
		cParams.colorFormat = NVBUF_COLOR_FORMAT_YUV422; break;
#endif
	default:
		NVMPI_LOG(NVMPI_LOG_ERROR, "Unsupported capture format %#x", format.fmt.pix_mp.pixelformat);
		numberCaptureBuffers = 0;
		return false;
	}
	//remembered for the destination pool (same colorimetry/range, #163)

	cParams.width = pix.width;
	cParams.height = pix.height;
	cParams.layout = NvBufferLayout_BlockLinear;
#ifdef WITH_NVUTILS
	if (decoder_pixfmt == V4L2_PIX_FMT_MJPEG) cParams.layout = NVBUF_LAYOUT_PITCH;
	cParams.memType = NVBUF_MEM_SURFACE_ARRAY;
	cParams.memtag = NvBufSurfaceTag_VIDEO_DEC;

	//NvUtils path: allocate all buffers in one call, then resolve the
	//NvBufSurface view of each fd for use with NvBufSurfTransform.
	ret = nvmpi_alloc_surfaces(&cParams, numberCaptureBuffers, dmaBufferFileDescriptor);
	if (ret < 0) {
		NVMPI_LOG(NVMPI_LOG_ERROR, "Failed to create capture-plane buffers (code=%d)", ret);
		/* nvmpi_alloc_surfaces is all-or-nothing — no partial cleanup needed. */
		numberCaptureBuffers = 0;
		return false;
	}
	for (int index = 0; index < numberCaptureBuffers; index++)
	{
		ret = NvBufSurfaceFromFd(dmaBufferFileDescriptor[index], (void**)(&(dmaBufferSurface[index])));
		if (ret == 0 && dmaBufferSurface[index] && dmaBufferSurface[index]->surfaceList) {
			const auto &surface = dmaBufferSurface[index]->surfaceList[0];
			const auto &pp = surface.planeParams;
			if (surface.colorFormat != cParams.colorFormat || pix.num_planes == 0 ||
			    pp.num_planes != pix.num_planes || pp.num_planes > NVBUF_MAX_PLANES || pp.num_planes > VIDEO_MAX_PLANES)
				ret = -1;
			for (unsigned int j = 0; ret == 0 && j < pp.num_planes; ++j) {
				if (pp.pitch[j] < pix.plane_fmt[j].bytesperline || pp.psize[j] < pix.plane_fmt[j].sizeimage ||
				    pp.pitch[j] < announced.plane_fmt[j].bytesperline || pp.psize[j] < announced.plane_fmt[j].sizeimage)
					ret = -1;
			}
		} else { ret = -1; }
		if (ret < 0) {
			NVMPI_LOG(NVMPI_LOG_ERROR,
				  "Failed to get surface for buffer %d (code=%d); "
				  "cleaning up %d allocated fds", index, ret, numberCaptureBuffers);
			/* Destroy all batch-allocated fds — the batch allocation succeeded so
			 * all numberCaptureBuffers fds are valid. */
			for (int j = 0; j < numberCaptureBuffers; j++) {
				NvBufferDestroy(dmaBufferFileDescriptor[j]);
				dmaBufferFileDescriptor[j] = -1;
			}
			numberCaptureBuffers = 0;
			return false;
		}
	}
#else
	//legacy nvbuf_utils path: allocate the buffers one by one
	cParams.payloadType = NvBufferPayload_SurfArray;
	cParams.nvbuf_tag = NvBufferTag_VIDEO_DEC;

	for (int index = 0; index < numberCaptureBuffers; index++)
	{
		ret = NvBufferCreateEx(&dmaBufferFileDescriptor[index], &cParams);
		if (ret < 0) {
			NVMPI_LOG(NVMPI_LOG_ERROR,
				  "Failed to create buffer %d/%d (code=%d); "
				  "cleaning up %d allocated fds", index, numberCaptureBuffers, ret, index);
			/* Destroy fds allocated so far (0..index-1). */
			for (int j = 0; j < index; j++) {
				NvBufferDestroy(dmaBufferFileDescriptor[j]);
				dmaBufferFileDescriptor[j] = -1;
			}
			numberCaptureBuffers = 0;
			return false;
		}
	}
#endif

	if (dec->capture_plane.reqbufs(V4L2_MEMORY_DMABUF, numberCaptureBuffers) < 0 ||
	    dec->capture_plane.getNumBuffers() < (unsigned)minimumDecoderCaptureBuffers ||
	    dec->capture_plane.getNumBuffers() > (unsigned)numberCaptureBuffers)
		return false;
	return startCaptureQueue();
}

//Enqueue every CAPTURE-plane buffer to the decoder (all of them are empty:
//a STREAMOFF returns the queued ones to us). Used after the plane setup and
//by flush(), which re-arms the plane without a new resolution event (#162).
//Capture thread or, with the thread joined, the user thread. 0 or -1.
int nvmpi_dec_ctx::requeueDecoderCapturePlane()
{
	int ret = 0;

	for (uint32_t i = 0; i < dec->capture_plane.getNumBuffers(); i++)
	{
		struct v4l2_buffer v4l2_buf;
		struct v4l2_plane planes[MAX_PLANES];

		memset(&v4l2_buf, 0, sizeof(v4l2_buf));
		memset(planes, 0, sizeof(planes));

		v4l2_buf.index = i;
		v4l2_buf.m.planes = planes;
		v4l2_buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
		if (!driver_capture) v4l2_buf.m.planes[0].m.fd = dmaBufferFileDescriptor[i];

		ret = dec->capture_plane.qBuffer(v4l2_buf, NULL);
		if (ret < 0) {
			const int q_errno = errno;
			/* Partial init is worse than no init — remaining buffers
			 * never reach the driver queue, leading to silent capture
			 * starvation.  Return early so the caller can handle the
			 * error (or fail-fast on the next decode call). */
			NVMPI_LOG(NVMPI_LOG_ERROR,
			          "capture plane qBuffer failed at buffer %d/%d (errno=%d)",
			          i, dec->capture_plane.getNumBuffers(), q_errno);
			return -1;
		}
	}

	return 0;
}

//Tear down the CAPTURE plane: STREAMOFF, unmap/release the V4L2 buffers
//(deinitPlane issues REQBUFS with count 0) and destroy our DMA buffers.
//Called on resolution change (before re-init) and from nvmpi_decoder_close.
bool nvmpi_dec_ctx::deinitDecoderCapturePlane()
{
	if (numberCaptureBuffers == 0)
		return true;

	if (dec->capture_plane.getStreamStatus() && dec->capture_plane.setStreamStatus(false) < 0) return false;
	// bypass deinitPlane() — it calls waitForDQThread() which touches MMAPI
	// DQ thread state the decoder never uses (we use std::thread instead);
	// for DMABUF the only work deinitPlane() does beyond that is reqbufs(0)
	if (dec->capture_plane.reqbufs(driver_capture ? V4L2_MEMORY_MMAP : V4L2_MEMORY_DMABUF, 0) < 0) return false;
	destroyCaptureSurfaces();
	return true;
}

void nvmpi_dec_ctx::destroyCaptureSurfaces()
{
	int ret;
	for (int index = 0; index < numberCaptureBuffers; index++)
	{
		if (dmaBufferFileDescriptor[index] >= 0)
		{
			// nvv4l2 closes its MMAP exports inside REQBUFS(0) or
			// device close. Only imported allocations belong to us.
			if (!driver_capture) {
				ret = NvBufferDestroy(dmaBufferFileDescriptor[index]);
				TEST_ERROR(ret < 0, "Failed to Destroy NvBuffer", ret);
			}
#ifdef WITH_NVUTILS
			dmaBufferSurface[index] = nullptr;
#endif
			dmaBufferFileDescriptor[index] = -1;
		}
	}
	numberCaptureBuffers = 0;
	driver_capture = false;
	return;
}
