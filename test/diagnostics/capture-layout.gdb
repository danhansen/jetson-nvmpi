set pagination off
set confirm off
set breakpoint pending on
set print thread-events off
set debuginfod enabled off
set substitute-path /src /w/artifacts
break nvmpi_dec_planes.cpp:177
commands
silent
printf "negotiated capture: fourcc=%#x width=%u height=%u planes=%u\n",format.fmt.pix_mp.pixelformat,format.fmt.pix_mp.width,format.fmt.pix_mp.height,format.fmt.pix_mp.num_planes
printf "requested allocation: color_format=%u width=%u height=%u buffers=%u\n",cParams.colorFormat,cParams.width,cParams.height,numberCaptureBuffers
continue
end
break nvmpi_dec_planes.cpp:225
commands
silent
printf "allocated first surface: color_format=%u width=%u height=%u planes=%u\n",dmaBufferSurface[0]->surfaceList[0].colorFormat,dmaBufferSurface[0]->surfaceList[0].width,dmaBufferSurface[0]->surfaceList[0].height,dmaBufferSurface[0]->surfaceList[0].planeParams.num_planes
continue
end
run
