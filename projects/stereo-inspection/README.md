# Stereo Vision-Based 3D Visual Inspection System

Capstone Design II · Team Lead, 4-member team\
Mar. 2026 – Jun. 2026

C++, Python, OpenCV, MFC, Basler Pylon, OpenGL, Flask, MySQL

## Overview

A stereo vision system for inspecting missing, damaged, lifted, and tilted components on Relay Shield boards.

## My Role

- ChArUco-based mono/stereo calibration, error analysis, and sample filtering
- Custom stereo matching, OpenCV StereoSGBM integration, and disparity refinement
- 3D reconstruction, PCB plane compensation, and ROI-based inspection
- Mechanical design and fabrication of the internal frame, camera and adjustable LED mounts, and sorting fixtures, including 3D modeling and printing
- Integration of the stopper, sorting motor and linear actuator into the inspection mechanism; MFC-to-Arduino serial commands for motor motion and LED brightness ([controller](src/ArduinoSerialController.cpp))
- Sending inspection measurements and images from MFC to a [Flask backend](src/inspection_web/app.py), storing results in MySQL, and building [web pages](src/inspection_web/templates/) to browse, compare and edit inspection runs

My 3D inspection work also included structured light and phase measuring profilometry (PMP). The implementation and calibration results below cover the stereo vision pipeline.

## System Architecture

The calibration application estimates the camera parameters and exports them for the inspection application. The inspection program captures a stereo pair, rectifies both images, estimates disparity, and measures component heights relative to the PCB.

```mermaid
flowchart LR
    A[Basler stereo cameras] --> B[Rectification]
    C[Camera calibration] --> B
    B --> D[Disparity estimation]
    D --> E[3D reconstruction]
    E --> F[PCB plane compensation]
    F --> G[ROI inspection]
    G --> H[MFC result views]
    G --> I[Flask API and MySQL]
```

The MFC views display disparity, depth, component statistics, and inspection decisions. The web interface stores inspection runs and images for later comparison.

## Camera Calibration

I used ChArUco corners with common IDs for mono/stereo calibration. Calibration estimated lens distortion and stereo rotation/translation, followed by stereo rectification.

I compared sample-level reprojection errors and vertical alignment after rectification before selecting calibration images. The presentation experiment describes Median/MAD filtering. The included calibration implementation uses a median-based limit, `max(baseLimit, 2 × median)`, to reject high-error samples.

ChArUco IDs establish correspondence between the two cameras. Monocular calibration estimates intrinsics and distortion for each camera; stereo calibration estimates their relative rotation and translation. Rectification then maps corresponding points onto horizontal scanlines.

## Stereo Matching

**Custom pipeline:** AD-Census → CBCA → 8-direction SGM → WTA → Sub-pixel refinement → Left-right consistency check → Speckle filtering

The application also includes OpenCV StereoSGBM. Users can select either matcher; StereoSGBM is selected at startup.

| Stage | Implementation |
| --- | --- |
| Matching cost | Combine truncated absolute intensity differences with Census Hamming distance |
| Local aggregation | Build cross-shaped support regions using intensity similarity and aggregate costs with CBCA |
| Path aggregation | Accumulate costs in eight directions with penalties for disparity changes |
| Disparity selection | Select the minimum-cost disparity, check uniqueness, and refine it with sub-pixel interpolation |
| Consistency | Compare left and right estimates and remove small disconnected disparity regions |
| Refinement | Separate custom, SGBM, and SGBM + WLS paths expose different filtering options |

The matching result contains floating-point disparity and depth maps, visualization images, and valid/hole/left-right failure percentages.

## 3D Reconstruction and Inspection

Disparity is converted into 3D geometry. Since raw Z values include PCB inclination, the system estimates a PCB reference plane using least squares and repeatedly excludes samples with large residuals. Heights are then measured relative to this plane.

The presentation overview lists **10 ROIs: 4 relays, 3 pins, 2 terminals, and 1 switch**. The application supports editable ROI definitions; its default configuration contains 12 entries, including diode regions and a separate tilt region.

| Inspection | Measurements |
| --- | --- |
| Missing component | Height drop and the fraction of low regions relative to a normal-board baseline |
| Damage | Low-height regions and their connected area |
| Lift | High-height regions relative to the reference |
| Tilt | Left/right or top/bottom height differences and plane-angle differences |
| Insufficient depth | Valid-pixel and hole coverage, with a review state when a decision is unreliable |

The normal-board baseline is built from repeated measurements. Component-specific thresholds are applied after plane compensation, so board inclination and component height are handled separately.

## Result Storage

The MFC application sends measurements and inspection images to Flask. MySQL stores runs, component results, ROI definitions, and normal-board baselines. The web pages support browsing results, opening individual runs, comparing measurements, and editing records.

The web service is intended for the local inspection setup. Database credentials belong in a local `.env` file; the repository includes an empty configuration example.

## Results

**Calibration / alignment results**

| Metric | Before | After |
| --- | ---: | ---: |
| Stereo RMS | 1.1934 | 0.5237 |
| Vertical alignment error | 0.9831 | 0.1172 |

These values describe camera calibration and alignment, not defect detection accuracy.

## Demo

[Watch the demo](https://youtu.be/ZK0_FKGwFLk)

![Normal and defective board inspection examples](assets/inspection-results.png)

Normal-board and defective-board examples from the final presentation.

## Source Code

| File | Purpose |
| --- | --- |
| [CalibrationCore.cpp](calibration/CalibrationCore.cpp) | Pattern detection, calibration, sample filtering, and rectification evaluation |
| [Basler_StereoDlg.cpp](calibration/Basler_StereoDlg.cpp) | Calibration workflow and export |
| [CStereo.cpp](src/CStereo.cpp) | Camera acquisition, calibration loading, and rectification |
| [StereoMatching.cpp](src/StereoMatching.cpp) | Custom matching and OpenCV SGBM/WLS paths |
| [Camera_CalibrationDlg.cpp](src/Camera_CalibrationDlg.cpp) | Plane compensation, ROI measurements, baseline comparison, and inspection flow |
| [DepthGraph3D.cpp](src/DepthGraph3D.cpp) | OpenGL depth visualization |
| [app.py](src/inspection_web/app.py) | Flask routes, MySQL records, and result views |

[Build and run](docs/implementation.md) · [Calibration experiment](docs/experimental-notes.md)

## Presentation

[Full team presentation](docs/presentation.pdf) — stereo vision on slides 14–22, structured light on slides 23–29, and phase measuring profilometry on slides 30–36.

[Weekly presentations](docs/weekly-presentations.pdf) — 11 slides, in Korean.

During Capstone Design II, I gave weekly presentations on papers I studied and methods I implemented and tested. The slides cover camera calibration, stereo matching, depth measurement, and camera/fixture experiments.

## Calibration variants and printable fixtures

[Checkerboard solution](calibration-variants/checkerboard/Basler_Stereo.sln) · [Additional ChArUco solution](calibration-variants/charuco/Basler_Stereo.sln) · [Nine printable fixtures](hardware/)
