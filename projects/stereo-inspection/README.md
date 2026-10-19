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
- Camera, lighting, and fixture adjustment
- MFC inspection result integration with Flask and MySQL

Structured Light and Phase Measuring Profilometry (PMP) were handled by other team members.

## Camera Calibration

I used ChArUco corners with common IDs for mono/stereo calibration. Calibration estimated lens distortion and stereo rotation/translation, followed by stereo rectification.

I compared reprojection and vertical alignment errors across samples and used Median/MAD-based filtering to remove outliers.

## Stereo Matching

**Custom pipeline:** AD-Census → CBCA → 8-direction SGM → WTA → Sub-pixel refinement → Left-right consistency check → Speckle filtering

The application also includes OpenCV StereoSGBM. Users can select either matcher; StereoSGBM is selected at startup.

## 3D Reconstruction and Inspection

Disparity is converted into 3D geometry. Since raw Z values include PCB inclination, the system estimates a PCB reference plane using least squares and repeatedly excludes samples with large residuals. Heights are then measured relative to this plane.

Inspection covers **10 ROIs: 4 relays, 3 pins, 2 terminals, and 1 switch**. Measurements include average/maximum height, valid depth coverage, local high/low regions, directional height differences, and plane angle differences.

## Results

**Calibration / alignment results**

| Metric | Before | After |
| --- | ---: | ---: |
| Stereo RMS | 1.1934 | 0.5237 |
| Vertical alignment error | 0.9831 | 0.1172 |

These values describe camera calibration and alignment, not defect detection accuracy.

## Demo

[Watch the demo](https://youtu.be/ZK0_FKGwFLk)

[Experiment notes](docs/experimental-notes.md)
