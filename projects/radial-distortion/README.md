# Radial Distortion Calibration and Restoration

Computer Vision Coursework

C++, MFC, OpenCV

## Distortion and Restoration

A desktop experiment that generates radial distortion, estimates coefficients, and restores an image. I worked on least-squares/SVD estimation, Newton iteration, and inverse image mapping.

Reference pattern → synthetic distortion → coefficient estimation → inverse mapping → restored image

## Implementation

The experiment starts with a dot-grid reference image and applies a radial model to generate a distorted image. Corresponding reference and distorted radii provide the observations for coefficient estimation.

Least-squares estimation uses SVD to solve for the radial coefficients. Newton iteration is used when an inverse radius is needed. Image restoration maps output locations back into the input image rather than scattering source pixels into the output.

The grid makes the effect visible: displacement grows with distance from the distortion center, and restored points can be compared with the reference layout.

## Result

![Original, synthetically distorted, and restored dot-grid images](assets/restoration-example.png)

Restoration of a synthetically distorted dot grid.

[Presentation PDF](docs/presentation.pdf)

[Source](src/Radial%20DistortionDlg.cpp) · [Visual Studio project](src/Radial%20Distortion.sln) · [Build requirements](../../docs/REPRODUCIBILITY.md)
