# Laser Triangulation-Based 3D Scanner

Team Lead, 2-member team\
May 2026 – Jun. 2026

C++, Python, OpenCV, MFC, OpenGL

## Overview

A camera, laser, and moving stage capture surface profiles for 3D reconstruction and height measurement.

## My Role

- Laser centerline detection and sub-pixel processing
- Camera-ray/laser-plane intersection and 3D point reconstruction
- Reference-plane compensation and height measurement
- OpenGL point cloud visualization

## Laser Center Detection

Gaussian filtering → Laplacian-based edge detection → Linear sub-pixel interpolation → Centerline calculation → 7-pixel moving-average smoothing

## 3D Reconstruction

3D coordinates are calculated from the intersection of each camera ray with the laser plane. Reference-plane inclination is compensated before measuring object height.

## Results

| Test Object | Reference | Measured | Absolute Error |
| --- | ---: | ---: | ---: |
| Object 1 | 42.88 mm | 42.93 mm | 0.05 mm |
| Object 2 | 61.00 mm | 61.14 mm | 0.14 mm |

[Experiment notes](docs/experimental-notes.md)
