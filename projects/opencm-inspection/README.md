# Automated Visual Inspection and Sorting System for OpenCM485 Boards

Capstone Design I · Team Lead, 5-member team\
Sep. 2025 – Dec. 2025

C++, MFC, OpenCV, Basler Pylon, Arduino, MySQL

## Overview

An automated visual inspection and sorting system for scratches, missing components, and damaged regions on OpenCM485 boards.

## Inspection Flow

Basler camera → reference-image registration → ROI localization → defect inspection → MFC results → sorting and storage

The board must be aligned with the reference image before comparing component regions. The conveyor and fixtures position the board for acquisition, while the software maps the reference ROIs into the inspection image.

## My Role

- SURF-based registration, automatic ROI localization, and defect inspection
- Frame design and component layout, 3D modeling and printing of fixtures for the camera, lighting and sorting mechanism
- MFC-to-Arduino serial communication for ultrasonic distance readings, conveyor stopping and sorting-bin motor control
- Camera and LED positioning, including tests at 90°, 75° and 60° to examine how shadows affected inspection
- MySQL inspection result storage

## Image Registration and ROI Detection

SURF → K-NN Matching → Ratio Test → RANSAC Homography → Image Registration → ROI Localization

The reference and inspection images are aligned to automatically locate the regions to inspect.

1. Convert the board image to grayscale and reduce small image noise.
2. Extract SURF keypoints and descriptors from the reference and inspection images.
3. Compare nearest descriptor matches and reject ambiguous pairs with the ratio test.
4. Estimate a homography with RANSAC to limit the influence of incorrect matches.
5. Transform the reference regions into the current image and inspect each ROI.

This registration step handles board displacement and rotation before image differencing.

## Defect Inspection

Registered reference and inspection images are compared using image differencing and thresholding. Morphological operations and contour analysis identify candidate regions, which are evaluated using ROI-specific decision criteria.

Small contours are rejected by area. The remaining changed regions are compared with the ROI-specific thresholds. I implemented SURF-based registration and scratch inspection, and worked on the template-matching, SVM and KNN modules for component inspection.

## System Integration

Basler image acquisition is connected to an Arduino-controlled conveyor and sorting mechanism, with inspection results stored in MySQL. I repeatedly adjusted the camera and lighting fixtures to stabilize image capture.

## Results

**ROI localization success**

| ROI | Before adjustment | After adjustment |
| --- | ---: | ---: |
| ROI 1 | 50% | 90% |
| ROI 2 | 50% | 90% |
| ROI 3 | 80% | 100% |

Each value is based on 10 repeated ROI localization trials per condition. The comparison concerns the camera/fixture adjustment and ROI localization, not defect detection accuracy.

![Inspection result interface](assets/inspection-interface.png)

The result view lists inspection time, feature counts, candidate defects, decisions, and saved image paths.

## Demo

[Watch the demo](https://youtu.be/JhmQTCMSNa4)

[Fixture experiment](docs/experimental-notes.md)

## Presentation

[Presentation PDF](docs/presentation.pdf) — my SURF inspection section is on slides 14–16.

[Weekly presentations](docs/weekly-presentations.pdf) — 9 slides, in Korean.

During Capstone Design I, I gave weekly presentations on papers I studied and methods I implemented and tested. The slides cover SURF registration, ROI inspection, camera/lighting adjustments, and hardware integration.

## Implementation and hardware

[MFC application](src/CapstoneDlg.cpp) · [SURF registration](src/SurfMatcher.cpp) · [Basler camera](src/BaslerCamera.cpp) · [Three printable fixtures](hardware/)
