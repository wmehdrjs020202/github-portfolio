# Financial Time-Series Forecasting and Model Comparison

Artificial Intelligence Coursework

Python, PyTorch, scikit-learn, pandas, NumPy, Matplotlib

## Overview

A comparison of next-observation price forecasts for NVDA, Gold Futures, and Bitcoin. Models predict next-period log returns, which are converted back to prices.

## Experimental Setup

Data: NVDA, Gold Futures, and Bitcoin price series from Investing.com.

Train → Validation → Test splits preserve time order, with normalization fitted on training data.

- Features: F0 Close; F1 OHLC; F2 OHLC + Volume; F3 adds return, moving-average, volatility, price-range, and volume indicators.
- Related assets, lookbacks of 20/60/120 observations, and training histories of 1/3/5 years were compared.
- Conditions were selected sequentially: compare one factor, keep the selected setting, then compare the next.

## Model Comparison

Simple RNN, LSTM, GRU, and Linear Regression were compared with a previous-close (Naive) baseline, which predicts that the next price equals the current close.

Price forecasts were evaluated with MAE and MAPE. Neural-network training loss was normalized log-return MSE.

## Forecasting Pipeline

Market CSVs are aligned by observation date. Feature construction precedes sequence generation, and normalization parameters are fitted on the training period. A sequence model predicts the next normalized log return; the prediction is converted back into a price for comparison with the observed next close.

The previous-close baseline is evaluated on the same target dates as each model. This matters because a small price error alone does not show that a learned model improves over persistence.

## Walk-Forward Validation

After reviewing test results, I added four historical validation windows using only pre-test data, with 42 candidate observations per window. Comparisons included multiple seeds, seed averaging, prediction shrinkage, model combinations, and model + Naive combinations.

## Results

Selected models did not consistently outperform the previous-close baseline on the held-out test period. For NVDA, selected Linear Regression had **Test MAE 3.913 USD**, compared with **Naive MAE 2.856 USD**.

**Historical walk-forward MAE — USD, pre-test data**

| Asset | Selected Combination | Walk-Forward MAE | Naive MAE |
| --- | --- | ---: | ---: |
| NVDA | Simple RNN + LSTM | 3.819 | 3.883 |
| GOLD | Simple RNN + LSTM + GRU | 65.110 | 65.621 |
| BTC | GRU + Previous Close | 997.260 | 999.449 |

More features, longer lookbacks, and longer training histories did not consistently reduce MAE. A model selected on one validation period did not necessarily remain better in the next period.

## Report and Implementation

[Full report PDF](docs/report.pdf)

The report includes the feature/history comparisons, selected settings, test results, and subsequent walk-forward experiments. Test-period results and pre-test walk-forward results are kept separate in the result tables.

[Source and run instructions](docs/implementation.md) · [Figures](docs/figures.md) · [Result tables](docs/results.md)
