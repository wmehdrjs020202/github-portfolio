# Source and Run Instructions

## Included code

| File | Purpose |
| --- | --- |
| [data.py](../src/data.py) | CSV parsing, feature construction, chronological splits, scaling, and walk-forward inputs |
| [experiment.py](../src/experiment.py) | Model training, sequential comparison, evaluation, and forecast modes |
| [plots.py](../src/plots.py) | Experiment plots |
| [report_assets.py](../src/report_assets.py) | Figure/table export from saved results |
| [test_experiment.py](../src/test_experiment.py) | Synthetic-data and experiment-integrity checks |
| [config.json](../src/config.json) | Dates, models, comparison settings, and availability assumptions |
| [requirements.txt](../src/requirements.txt) | Dependency requirements |
| [build_notebook.py](../src/build_notebook.py) | Generate a new output-free Colab notebook from the included code |

## Run locally

From this project's `src` directory, create a separate Python environment and install the requirements:

```text
python -m pip install -r requirements.txt
python build_notebook.py
python -m unittest -v test_experiment
```

Generate the notebook before running tests; the tests compare it with the source code.

Prepare NVDA.csv, GOLD.csv, BTC.csv, and the related-asset CSVs listed in the configuration, using the Investing.com OHLCV format. Raw market data is not distributed with the code. Keep input and output paths separate and use a new output folder.

```text
python experiment.py --mode report --data ../data --out ../outputs/report
```

The `robustness` and `forecast_only` modes use a compatible report directory from a previous run. The summary CSVs cannot be used as report inputs. Plots of price series also need the corresponding input data.

## Scope

The initial sequential comparison used lookbacks 20/60/120. The later NVDA walk-forward search used 10/20/40/60; GOLD and BTC retained the original selected input conditions. Scaling is fitted separately within each training fold, and related-asset availability delays are applied before joining observations.

The dependency list specifies minimum versions.
