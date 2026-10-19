# UPC-A Generation and Camera Recognition

Computer Vision Coursework

C++, MFC, OpenCV

## Encoding and Recognition

An application for generating UPC-A barcodes and decoding them from camera images. I worked on check-digit validation, perspective and rotation correction, and scan-profile decoding.

Camera → barcode candidate → geometric correction → scan profile → digit decoding → checksum validation

## Generation

The generator validates the UPC-A check digit and maps the digits to the left and right encoding patterns. Start, center, and end guards separate the symbol regions before drawing the bars.

## Recognition Pipeline

1. Acquire a camera frame and form a grayscale/binary representation.
2. Find a barcode candidate and correct perspective and rotation.
3. Extract the barcode region and sample a horizontal intensity profile.
4. Decode bar/space patterns into digits and verify the checksum.

The interface displays the processing stages alongside the decoded value, making it possible to inspect where localization or decoding fails.

## Camera Input

Blur, low contrast, occlusion, and perspective can disrupt decoding.

## Example and Presentation

![Barcode generation and camera recognition](assets/recognition-example.png)

[Watch the demo (MP4, 41 s)](assets/videos/barcode-recognition.mp4)

[Presentation PDF](docs/presentation.pdf)

[Source](src/Bar_CodeDlg.cpp) · [Visual Studio project](src/Bar_Code.sln) · [Build requirements](../../docs/REPRODUCIBILITY.md)
