# CNN Robustness and Feature Representation Analysis

Deep Learning Coursework

Python, PyTorch, TensorFlow/Keras, NumPy, scikit-learn, Matplotlib

## Overview

CNN feature visualization and classification experiments using MNIST and Fashion-MNIST.

## Feature Visualization

I trained a five-convolution-layer CNN on MNIST and compared feature maps from shallow and deeper layers.

The notebook records activations from the convolution layers and displays selected channels. This allows the filters' responses to strokes, edges, and digit structure to be compared across depth. The MNIST run recorded 99.3% test accuracy.

## Robustness Experiment

On Fashion-MNIST, I compared changes in classification with Gaussian noise, noise augmentation, dropout, and class complexity.

The Fashion-MNIST notebook separates the clean-training model from the model trained with noisy inputs. Both are evaluated with the same noisy test images so that the effect of training-time noise can be compared directly. Additional cells examine dropout and the difference between the MNIST and Fashion-MNIST tasks.

## Results

Both models were evaluated on the same noisy test set.

| Training | Accuracy on Noisy Test Set |
| --- | ---: |
| Clean data | 50.21% |
| Noise augmentation | 83.58% |

Each noisy-test result comes from one run. The accuracy change describes this experiment and is not a multi-seed estimate.

## Reading the Code

| Notebook | Contents |
| --- | --- |
| `feature_maps.ipynb` | MNIST preprocessing, CNN training, evaluation, and convolution activation plots |
| `robustness.ipynb` | Fashion-MNIST classification, Gaussian noise, augmentation, and dropout experiments |

The notebooks download MNIST or Fashion-MNIST. Use the corresponding [PyTorch](requirements-pytorch.in) or [TensorFlow/Keras](requirements-tensorflow.in) dependency list when running them.

[Feature visualization notebook](src/feature_maps.ipynb) · [Noise experiment notebook](src/robustness.ipynb)

[Experiment notes](docs/experimental-notes.md)
