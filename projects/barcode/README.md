# UPC-A Generation and Camera Recognition

Computer Vision Coursework

C++, MFC, OpenCV

## Encoding and Recognition

An application for generating UPC-A barcodes and decoding them from camera images. I worked on check-digit validation, perspective and rotation correction, and scan-profile decoding.

Camera → barcode candidate → geometric correction → scan profile → digit decoding → checksum validation

## Camera Input

Blur, low contrast, occlusion, and perspective can disrupt decoding.

[Source](src/Bar_CodeDlg.cpp) · [Visual Studio project](src/Bar_Code.sln) · [Build requirements](../../docs/REPRODUCIBILITY.md)
