# Seoul Bike Demand Classification

Machine Learning Coursework

Python, scikit-learn, pandas, NumPy, Matplotlib

## Model Comparison

I compared four individual classifiers and four ensembles using station-month rental records from Seoul Open Data Plaza: Logistic Regression, Decision Tree, Linear SVM, KNN, Voting, Bagging, Random Forest, and Stacking.

Categorical features use one-hot encoding, and numeric features are scaled. The experiment used 13,794 samples with a stratified 80/20 split.

## Data and Evaluation

The target is a binary high-demand label derived from monthly rental counts. Numeric and categorical inputs are processed before model fitting, and the same stratified split is used for the classifier comparison.

Accuracy summarizes correct predictions across both classes. F1 summarizes the balance between precision and recall for the positive class; the CSV also contains precision and recall separately.

## Results

| Model | Accuracy | F1 |
| --- | ---: | ---: |
| Linear SVM | 94.64% | 0.9132 |
| Logistic Regression | 92.39% | 0.8782 |
| Decision Tree | 75.75% | 0.6510 |
| KNN | 79.45% | 0.6130 |
| Stacking Ensemble | 95.00% | 0.9173 |
| Bagging Ensemble | 90.54% | 0.8415 |
| Voting Ensemble | 89.60% | 0.8120 |
| Random Forest | 77.53% | 0.6420 |

Demand labels use the full dataset's 70th percentile before splitting. The random station-month split can include the same station in both sets, so these scores do not measure future-period or unseen-station performance.

[Full report PDF](docs/report.pdf)

[Source](src/ensemble_classification.py) · [Model scores](results/metrics.csv) · [Data and dependencies](../../docs/REPRODUCIBILITY.md)
