# Seoul Bike Demand Classification

Machine Learning Coursework

Python, scikit-learn, pandas, NumPy, Matplotlib

## Model Comparison

I compared four individual classifiers and four ensembles using station-month rental records from Seoul Open Data Plaza: Logistic Regression, Decision Tree, Linear SVM, KNN, Voting, Bagging, Random Forest, and Stacking.

Categorical features use one-hot encoding, and numeric features are scaled. The experiment used 13,794 samples with a stratified 80/20 split.

## Results

| Model | Accuracy | F1 |
| --- | ---: | ---: |
| Stacking | 95.00% | 0.9173 |

Demand labels use the full dataset's 70th percentile before splitting. The random station-month split can include the same station in both sets, so these scores do not measure future-period or unseen-station performance.

[Source](src/ensemble_classification.py) · [Model scores](results/metrics.csv) · [Data and dependencies](../../docs/REPRODUCIBILITY.md)
