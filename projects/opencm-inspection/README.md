# Automated Visual Inspection and Sorting System for OpenCM485 Boards

Capstone Design I · Team Lead, 5-member team\
Sep. 2025 – Dec. 2025

C++, MFC, OpenCV, Basler Pylon, Arduino, MySQL

## Overview

An automated visual inspection and sorting system for scratches, missing components, and damaged regions on OpenCM485 boards.

## My Role

- SURF-based registration, automatic ROI localization, and defect inspection
- Camera setup and hardware integration
- MySQL inspection result storage

## Image Registration and ROI Detection

SURF → K-NN Matching → Ratio Test → RANSAC Homography → Image Registration → ROI Localization

The reference and inspection images are aligned to automatically locate the regions to inspect.

## Defect Inspection

Registered reference and inspection images are compared using image differencing and thresholding. Morphological operations and contour analysis identify candidate regions, which are evaluated using ROI-specific decision criteria.

## System Integration

Basler image acquisition is connected to an Arduino-controlled conveyor and sorting mechanism, with inspection results stored in MySQL. I repeatedly adjusted the camera and lighting fixtures to stabilize image capture.

## Results

**ROI localization success**

| ROI | Before adjustment | After adjustment |
| --- | ---: | ---: |
| ROI 1 | 50% | 90% |
| ROI 2 | 50% | 90% |
| ROI 3 | 80% | 100% |

Each value is based on 10 repeated ROI localization trials.

## Demo

[Watch the demo](https://youtu.be/JhmQTCMSNa4)

[Experiment notes](docs/experimental-notes.md)
