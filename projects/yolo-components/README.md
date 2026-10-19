# YOLO-Based Electronic Component Detection

Computer Vision Project\
Apr. 2026 – May 2026

C++, OpenCV DNN, Darknet, MFC, CUDA-enabled GPU training

## Overview

YOLO-based detection of electronic components on Arduino Uno boards, integrated into an MFC camera application.

## Dataset and Training

I built the dataset and manually annotated 73 images across nine component classes. I trained the model in Darknet on a CUDA-enabled GPU and compared detections at different training iterations to check for signs of overfitting.

![Manual component annotations on an Arduino Uno board](assets/annotation-example.png)

## MFC Integration

The trained model is loaded with OpenCV DNN in the MFC camera application. Confidence thresholding and non-maximum suppression (NMS) filter detections for live camera display.

## Results

| Training Images | Classes | Iterations | Average Training Loss |
| ---: | ---: | ---: | ---: |
| 73 | 9 | 18,000 | 0.625 |
