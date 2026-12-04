# Xavier NX decode qualification inventory

Inventory prepared before hardware qualification. DS-10184-001 v1.9 describes silicon capabilities. The Jetson Linux R35.7 Xavier NX guide describes multimedia software features, and the R35.6 MMAPI decoder table explicitly names T194. The private Fedora installation uses R36.5.2 userspace with a custom Xavier kernel. Availability in a particular FFmpeg build is a separate measurement.

| Compressed input | Documented coverage | Reference |
| --- | --- | --- |
| H.264/AVC | Baseline, Main, High; MVC with two views | Data sheet table 2-7 |
| HEVC | Main, Main 10, Main 12; Main 444 12; multiview (MV). Main 12 excludes monochrome. The 444 entry excludes 422/400. Include 8-, 10- and 12-bit 444 coverage separately. | Data sheet table 2-7 and notes |
| VP9 | Profile 0 and Profile 2; distinguish 10- and 12-bit profile 2 assets | Data sheet table 2-7 |
| VP8 | Listed for Xavier NX | R35.7 software guide |
| MPEG-1 Video, MPEG-2 Video, MPEG-4 Part 2 | T194 MMAPI entries; the data sheet summary also lists MPEG-2 and MPEG-4 | MMAPI decoder table |
| DivX 4 and DivX 5 | Separate T194 MMAPI compressed format entries; an AVI tag alone does not establish encoder conformance | MMAPI decoder table |
| VC-1 | Named in the hardware summary; absent from the cited T194 MMAPI table. Check the individual software interface. | Data sheet summary |
| JPEG and motion JPEG | Separate JPEG engine lists 420, 422 horizontal, 422 vertical, 444 and 400/grayscale. Test still sequences from the same clip and MJPEG carriage separately. | Data sheet section 2.7.3; MMAPI decoder table |

The MMAPI table assigns AV1 to T234 only. A FourCC returned by a shared NVIDIA binary is insufficient to add it to the T194 hardware list.

For each eventual fixture, record the encoder and options, independently verify the emitted bitstream's profile/chroma/depth (and both views for MVC/MV), and use a software decode of that exact encoded bitstream as the pixel reference. Compare frame count, ordering, crop, pitch, color range, and per-plane values in a common lossless comparison layout. Preserve separate outcomes for hardware decoder, VIC conversion, software fallback, unavailable encoder, and unavailable deployment codec. A software fallback is not evidence of hardware decode. Resolution/multistream throughput ceilings are separate from codec-correctness testing.

Sources: [NVIDIA Xavier NX DS-10184-001 v1.9, table 2-7 and JPEG section](https://makerselectronics.com/wp-content/uploads/2023/04/Jetson-Xavier-NX-Series-Modules-DS-10184-001_v1.9.pdf), [NVIDIA Xavier NX software features](https://docs.nvidia.com/jetson/archives/r35.7.0/DeveloperGuide/SO/JetsonXavierNxSeries.html), [NVIDIA T194 MMAPI decoder formats](https://docs.nvidia.com/jetson/archives/r35.6.0/ApiReference/group__V4L2Dec.html).
