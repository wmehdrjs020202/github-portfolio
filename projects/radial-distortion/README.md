# Radial Distortion Calibration and Restoration

Computer Vision Coursework

C++, MFC, OpenCV

## Distortion and Restoration

A desktop experiment that generates radial distortion, estimates coefficients, and restores an image. I worked on least-squares/SVD estimation, Newton iteration, and inverse image mapping.

Reference pattern → synthetic distortion → coefficient estimation → inverse mapping → restored image

## Result

![Original, synthetically distorted, and restored dot-grid images](assets/restoration-example.png)

Restoration of a synthetically distorted dot grid.

[Source](src/Radial%20DistortionDlg.cpp) · [Visual Studio project](src/Radial%20Distortion.sln) · [Build requirements](../../docs/REPRODUCIBILITY.md)
