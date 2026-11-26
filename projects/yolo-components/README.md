# YOLO-Based Electronic Component Detection

Computer Vision Project\
Apr. 2026 – May 2026

C++, OpenCV DNN, Darknet, MFC, CUDA-enabled GPU training

[MFC inference](src/YoloDlg.cpp) · [Training configuration](src/kdg/yolo-obj.cfg) · [Train/test split](src/kdg/data/) · [Evaluation code](evaluation/evaluate.py)

The Visual Studio solution expects the Darknet source and headers under `src/darknet-master` and the trained weights under `src/kdg/backup`. To train with your own local copy of the original frames and YOLO labels in `src/kdg/data/img`, run `sh train.sh /path/to/initial-or-checkpoint.weights` from `src/kdg`. The bundled split lists contain 58 training and 15 test frames. The historical `detect.sh` is a COCO example for a separate Darknet installation.

For the separate offline evaluation, install numpy, Pillow and opencv-python, then run `python evaluation/evaluate.py --model-dir src/kdg --output evaluation-results` from this project folder. Supply `backup/yolo-obj_final.weights` and the original labeled images. This script evaluates the original same-session split using its own scoring and NMS settings.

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

| Labeled images | Training frames | Test frames | Classes | Training iterations | Average training loss |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 73 | 58 | 15 | 9 | 18,000 | 0.625 |

The reported loss is a training value. A later [offline evaluation](evaluation/evaluate.py) of the saved weights on the 15 same-session test frames gave 130 true positives, 13 false positives and 5 missed objects at score 0.25 and IoU 0.50. Class-averaged 101-point AP at IoU 0.50 was 0.9590. This evaluates the offline decoder on the original split. Performance on new boards or lighting conditions remains unmeasured.

![Component detection example](assets/detection-example.png)

The presentation contains training notes and a detection example. Its setup snippets include intermediate configuration values; the table above records the reported training result.

## Demo

[Watch the demo (MP4, 46 s)](assets/videos/component-detection.mp4)

Application view from 00:10–00:56 of the presentation recording.

## Presentation

[Presentation PDF](docs/presentation.pdf)
