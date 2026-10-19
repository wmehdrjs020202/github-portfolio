# YOLO-Based Electronic Component Detection

Computer Vision Project\
Apr. 2026 – May 2026

C++, OpenCV DNN, Darknet, MFC, CUDA-enabled GPU training

## Overview

YOLO-based detection of electronic components on Arduino Uno boards, integrated into an MFC camera application.

## Dataset and Training

I built the dataset and manually annotated 73 images across nine component classes. I trained the model in Darknet on a CUDA-enabled GPU and compared detections at different training iterations to check for signs of overfitting.

![Manual component annotations on an Arduino Uno board](assets/annotation-example.png)

The nine classes are Switch, USB, Regulator, DC 5V, ATmega16U2, Oscillator, Capacitor, ATmega328P, and Pin. Each annotation records the class and normalized bounding-box center, width, and height.

The training workflow was image collection → manual annotation → class/data configuration → Darknet training → weight export → MFC inference. CUDA was used for GPU training.

## MFC Integration

The trained model is loaded with OpenCV DNN in the MFC camera application. Confidence thresholding and non-maximum suppression (NMS) filter detections for live camera display.

The application converts camera frames into model input, runs the network using the configuration and trained weights, and draws the retained boxes with their class labels. Confidence filtering removes weak candidates; NMS reduces overlapping detections of the same object.

## Results

| Training Images | Classes | Iterations | Average Training Loss |
| ---: | ---: | ---: | ---: |
| 73 | 9 | 18,000 | 0.625 |

The reported loss is a training value. A separate held-out mAP or detection-accuracy result is not reported here.

![Component detection example](assets/detection-example.png)

The presentation contains training notes and a detection example. Its setup snippets include intermediate configuration values; the table above records the reported training result.

## Demo

[Watch the demo (MP4, 46 s)](assets/videos/component-detection.mp4)

Application view from 00:10–00:56 of the presentation recording.

## Presentation

[Presentation PDF](docs/presentation.pdf)
