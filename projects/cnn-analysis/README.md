# CNN Robustness and Feature Representation Analysis

Deep Learning Coursework

Python, PyTorch, TensorFlow/Keras, NumPy, scikit-learn, Matplotlib

## Overview

CNN feature visualization and classification experiments using MNIST and Fashion-MNIST.

## Feature Visualization

I trained a five-convolution-layer CNN on MNIST and compared feature maps from shallow and deeper layers.

## Robustness Experiment

On Fashion-MNIST, I compared changes in classification with Gaussian noise, noise augmentation, dropout, and class complexity.

## Results

Both models were evaluated on the same noisy test set.

| Training | Accuracy on Noisy Test Set |
| --- | ---: |
| Clean data | 50.21% |
| Noise augmentation | 83.58% |

[Feature visualization notebook](src/feature_maps.ipynb) · [Noise experiment notebook](src/robustness.ipynb)

[Experiment notes](docs/experimental-notes.md)
