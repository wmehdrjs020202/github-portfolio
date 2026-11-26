# MFC Image Processing and Recognition

Image Processing Coursework

C++, MFC, OpenCV

[Visual Studio solution](src/tabctrl.sln) · [Image processing tabs and recognition code](src/)

## Application

A tabbed camera application for image transformations, background differencing, face detection, and card-digit recognition.

I worked on image-processing functions, face detection, and digit recognition.

## Methods

- Affine and perspective transforms
- Background differencing and contour filtering
- Digit normalization and K-NN recognition
- Haar Cascade face detection

## Processing Modules

| Module | Processing steps | Output |
| --- | --- | --- |
| Image geometry | Affine and perspective transformations | Transformed image |
| Background differencing | Compare the current frame with a reference and filter contours | Changed-region candidates |
| Digit recognition | Locate candidate digits, normalize their images, and classify with K-NN | Recognized digit labels |
| Face detection | Apply a Haar cascade to image regions | Face bounding boxes |

The MFC tabs separate the experiments so that the camera input and processed output can be compared. Background/reference images, the face cascade, and digit-training samples are loaded for their respective modules.

## Example

![Image processing application](assets/application-example.png)

The image shows the application layout before camera acquisition. The presentation covers digit recognition and face detection; no aggregate recognition-accuracy result is reported.

## Presentation

[Presentation PDF](docs/presentation.pdf)

[Source availability](../../docs/SOURCE_RELEASE_STATUS.md) · [Runtime requirements](../../docs/REPRODUCIBILITY.md)
