# Laser Triangulation-Based 3D Scanner

Team Lead, 2-member team\
May 2026 – Jun. 2026

C++, Python, OpenCV, MFC, OpenGL

[Visual Studio solution](src/Laser.sln) · [Laser reconstruction](src/LaserDlg.cpp) · [Motor control scripts](src/motor_server.py)

For the original Windows build, place the legacy OpenGL auxiliary and GLUT development files under `src/gl/` (including `glaux.h`, `glut.h`, `glu32.lib`, `glut32.lib` and `glut64.lib`). Supply the matching GLUT runtime for the target architecture when running the application.

## Overview

A camera, laser, and moving stage capture surface profiles for 3D reconstruction and height measurement.

The system follows the projected laser stripe across the surface. Each scan position contributes a profile, and the profiles are combined into a point cloud.

## My Role

- Laser centerline detection and sub-pixel processing
- Camera-ray/laser-plane intersection and 3D point reconstruction
- Reference-plane compensation and height measurement
- OpenGL point cloud visualization

## Laser Center Detection

Gaussian filtering → Laplacian-based edge detection → Linear sub-pixel interpolation → Centerline calculation → 7-pixel moving-average smoothing

The stripe is converted to grayscale and smoothed before applying the Laplacian. Sign changes along each image column identify candidate edges. Linear interpolation estimates the zero crossing between pixels, and the midpoint of an accepted edge pair gives the stripe center. Stripe-width checks reject unlikely pairs before smoothing the centerline.

## 3D Reconstruction

3D coordinates are calculated from the intersection of each camera ray with the laser plane. Reference-plane inclination is compensated before measuring object height.

For an image point `(u, v)`, the camera intrinsics define a ray through the pixel. Intersecting this ray with the laser plane gives a 3D point. The laser-plane orientation changes with the scan mechanism, so the plane used for reconstruction depends on scan position.

The measured reference board is not perfectly aligned with the apparatus. Subtracting its plane removes the background inclination before object heights are compared. OpenGL displays the reconstructed points and surface shape.

## Experimental Setup

The apparatus combines a camera, line laser, and motorized scanning mechanism. MFC handles image processing and visualization, while a Python motor-control component communicates with the hardware. Camera calibration and the initial laser/reference-plane relationship are set before scanning.

## Results

| Test Object | Reference | Measured | Absolute Error |
| --- | ---: | ---: | ---: |
| Object 1 | 42.88 mm | 42.93 mm | 0.05 mm |
| Object 2 | 61.00 mm | 61.14 mm | 0.14 mm |

The two rows are individual object measurements. They do not estimate repeatability across repeated scans.

![Laser scan and reconstruction](assets/scan-result.png)

[Measurement notes](docs/experimental-notes.md)

## Demo

- [Scanning setup (MP4, 38 s)](assets/videos/laser-scan-setup.mp4)
- [Scan and 3D reconstruction (MP4, 3 min 9 s)](assets/videos/scan-reconstruction.mp4)

## Presentation

[Presentation PDF](docs/presentation.pdf)
