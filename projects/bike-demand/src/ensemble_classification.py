"""
머신러닝 분류기 앙상블 기법 비교 실험

데이터셋: 서울 열린데이터광장 공공자전거 따릉이 대여소별 이용정보(월별)
목표: 대여소-월 단위 따릉이 수요 등급을 분류하고 단일 분류기와 앙상블 성능을 비교한다.
"""

from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from sklearn.compose import ColumnTransformer
from sklearn.ensemble import BaggingClassifier, RandomForestClassifier, StackingClassifier, VotingClassifier
from sklearn.linear_model import LogisticRegression
from sklearn.metrics import accuracy_score, f1_score, precision_score, recall_score
from sklearn.model_selection import train_test_split
from sklearn.neighbors import KNeighborsClassifier
from sklearn.pipeline import Pipeline
from sklearn.preprocessing import OneHotEncoder, StandardScaler
from sklearn.svm import LinearSVC
from sklearn.tree import DecisionTreeClassifier


RANDOM_STATE = 42
OUTPUT_DIR = Path("results")
SOURCE_PAGE_URL = "https://data.seoul.go.kr/dataList/OA-15249/F/1/datasetView.do"
RAW_RENTAL_PATH = OUTPUT_DIR / "seoul_bike_station_monthly_usage_latest.csv"
MODEL_DATASET_PATH = OUTPUT_DIR / "seoul_bike_demand_dataset.csv"
SOURCE_FILE_NAME = "서울특별시 공공자전거 대여소별 이용정보(월별)_25.7-12.csv"


def get_local_rental_data():
    if RAW_RENTAL_PATH.exists():
        return RAW_RENTAL_PATH, SOURCE_FILE_NAME

    raise FileNotFoundError(
        f"따릉이 원본 데이터 파일이 없습니다. 먼저 {RAW_RENTAL_PATH} 경로에 CSV 파일을 넣어주세요."
    )


def read_rental_csv(path):
    # CSV를 인코딩 후보를 바꿔 가며 읽는다.
    encodings = ["cp949", "euc-kr", "utf-8-sig", "utf-8"]
    last_error = None

    for encoding in encodings:
        try:
            return pd.read_csv(path, encoding=encoding)
        except UnicodeDecodeError as exc:
            last_error = exc

    raise UnicodeDecodeError(
        "unknown",
        b"",
        0,
        1,
        f"CSV 인코딩을 판별하지 못했습니다: {last_error}",
    )


def load_dataset():
    #공식 따릉이 데이터를 분류 모델 학습용 데이터셋으로 변환한다.
    raw_path, source_file_name = get_local_rental_data()
    raw_df = read_rental_csv(raw_path)

    if raw_df.shape[1] < 5:
        raise ValueError("대여정보 CSV의 열 개수가 예상보다 적습니다.")

    # 한글 원본 열 이름 인코딩 차이에 흔들리지 않도록 앞 5개 열을 표준 이름으로 바꾼다.
    rental_df = raw_df.iloc[:, :5].copy()
    rental_df.columns = ["district", "station_name", "year_month", "rent_count", "return_count"]

    rental_df["rent_count"] = pd.to_numeric(rental_df["rent_count"], errors="coerce")
    rental_df["return_count"] = pd.to_numeric(rental_df["return_count"], errors="coerce")
    rental_df["year_month"] = pd.to_numeric(rental_df["year_month"], errors="coerce")

    # 대여소명은 "108. 서교동 사거리"처럼 시작하므로 숫자 부분을 대여소번호로 추출한다.
    rental_df["station_number"] = rental_df["station_name"].astype(str).str.extract(r"(\d+)")[0]
    rental_df = rental_df.dropna(
        subset=["district", "station_name", "year_month", "rent_count", "station_number"]
    ).copy()

    rental_df["year"] = (rental_df["year_month"] // 100).astype(int)
    rental_df["month"] = (rental_df["year_month"] % 100).astype(int)

    # 월간 대여건수가 상위 30%이면 수요 높음, 나머지는 일반 수요로 분류한다.
    demand_threshold = rental_df["rent_count"].quantile(0.70)
    target = pd.Series((rental_df["rent_count"] >= demand_threshold).astype(int), name="target")
    target_names = np.array(["일반 수요(Normal Demand)", "수요 높음(High Demand)"])

    features = rental_df[["district", "station_number", "year", "month"]].copy()

    # 제출 자료에서 데이터 내용을 확인할 수 있도록 모델용 데이터셋을 따로 저장한다.
    output_df = pd.DataFrame(
        {
            "자치구": rental_df["district"],
            "대여소명": rental_df["station_name"],
            "기준년월": rental_df["year_month"].astype(int),
            "기준연도": rental_df["year"],
            "기준월": rental_df["month"],
            "대여소번호": rental_df["station_number"],
            "대여건수": rental_df["rent_count"].astype(int),
            "반납건수": rental_df["return_count"],
            "target": target,
            "수요등급": np.where(target == 1, target_names[1], target_names[0]),
        }
    )
    output_df.to_csv(MODEL_DATASET_PATH, index=False, encoding="utf-8-sig")

    selected_features = ["자치구", "대여소번호", "기준월"]
    feature_descriptions = {
        "자치구": "대여소가 위치한 서울시 자치구",
        "대여소번호": "대여소명 앞에 붙은 고유 번호",
        "기준월": "대여 실적이 집계된 월",
    }
    feature_preview = pd.DataFrame(
        {
            "대여소번호": pd.to_numeric(features["station_number"], errors="coerce"),
            "기준연도": features["year"],
            "기준월": features["month"],
        }
    ).describe().round(3)

    metadata = {
        "source_page_url": SOURCE_PAGE_URL,
        "source_file_name": source_file_name,
        "raw_path": raw_path,
        "model_dataset_path": MODEL_DATASET_PATH,
        "sample_count": len(features),
        "feature_count": features.shape[1],
        "demand_threshold": demand_threshold,
        "normal_count": int((target == 0).sum()),
        "high_count": int((target == 1).sum()),
    }

    return features, target, target_names, selected_features, feature_preview, feature_descriptions, metadata


def make_preprocessor():
    #범주형 특징은 원-핫 인코딩하고, 숫자 특징은 표준화한다.
    categorical_features = ["district", "station_number"]
    numeric_features = ["year", "month"]

    return ColumnTransformer(
        [
            ("categorical", OneHotEncoder(handle_unknown="ignore"), categorical_features),
            ("numeric", StandardScaler(), numeric_features),
        ]
    )


def make_base_estimators():
    #앙상블에서 재사용할 기본 분류기를 만든다.
    return [
        (
            "lr",
            LogisticRegression(max_iter=2000, random_state=RANDOM_STATE, class_weight="balanced"),
        ),
        (
            "dt",
            DecisionTreeClassifier(
                min_samples_leaf=2,
                random_state=RANDOM_STATE,
                class_weight="balanced",
            ),
        ),
        (
            "svm",
            LinearSVC(max_iter=5000, random_state=RANDOM_STATE, class_weight="balanced"),
        ),
        ("knn", KNeighborsClassifier(n_neighbors=9)),
    ]


def make_models():
    """단일 분류기 4개와 앙상블 분류기 4개를 구성한다."""
    preprocessor = make_preprocessor()

    single_models = {
        "Logistic Regression": Pipeline(
            [
                ("preprocess", preprocessor),
                (
                    "classifier",
                    LogisticRegression(max_iter=2000, random_state=RANDOM_STATE, class_weight="balanced"),
                ),
            ]
        ),
        "Decision Tree": Pipeline(
            [
                ("preprocess", preprocessor),
                (
                    "classifier",
                    DecisionTreeClassifier(
                        min_samples_leaf=2,
                        random_state=RANDOM_STATE,
                        class_weight="balanced",
                    ),
                ),
            ]
        ),
        "Linear SVM": Pipeline(
            [
                ("preprocess", preprocessor),
                (
                    "classifier",
                    LinearSVC(max_iter=5000, random_state=RANDOM_STATE, class_weight="balanced"),
                ),
            ]
        ),
        "KNN": Pipeline(
            [
                ("preprocess", preprocessor),
                ("classifier", KNeighborsClassifier(n_neighbors=9)),
            ]
        ),
    }

    # Voting: 여러 분류기의 예측 결과를 다수결로 결합한다.
    voting = Pipeline(
        [
            ("preprocess", preprocessor),
            ("classifier", VotingClassifier(estimators=make_base_estimators(), voting="hard")),
        ]
    )

    # Bagging: 의사결정나무 여러 개를 bootstrap 표본으로 학습해 결합한다.
    bagging = Pipeline(
        [
            ("preprocess", preprocessor),
            (
                "classifier",
                BaggingClassifier(
                    estimator=DecisionTreeClassifier(
                        min_samples_leaf=2,
                        random_state=RANDOM_STATE,
                        class_weight="balanced",
                    ),
                    n_estimators=100,
                    random_state=RANDOM_STATE,
                    n_jobs=-1,
                ),
            ),
        ]
    )

    # Random Forest: 여러 의사결정나무가 서로 다른 데이터/특징 조합을 보며 학습한다.
    random_forest = Pipeline(
        [
            ("preprocess", preprocessor),
            (
                "classifier",
                RandomForestClassifier(
                    n_estimators=200,
                    min_samples_leaf=2,
                    random_state=RANDOM_STATE,
                    class_weight="balanced_subsample",
                    n_jobs=-1,
                ),
            ),
        ]
    )

    # Stacking: 기본 모델들의 예측을 최종 로지스틱 회귀 모델이 다시 결합한다.
    stacking = Pipeline(
        [
            ("preprocess", preprocessor),
            (
                "classifier",
                StackingClassifier(
                    estimators=make_base_estimators(),
                    final_estimator=LogisticRegression(max_iter=2000, random_state=RANDOM_STATE),
                    cv=5,
                    n_jobs=-1,
                ),
            ),
        ]
    )

    ensemble_models = {
        "Voting Ensemble": voting,
        "Bagging Ensemble": bagging,
        "Random Forest": random_forest,
        "Stacking Ensemble": stacking,
    }

    return single_models, ensemble_models


def evaluate_models(models, x_train, x_test, y_train, y_test, model_group):
    """모델별 성능지표를 계산해 리스트로 반환한다."""
    rows = []

    for model_name, model in models.items():
        model.fit(x_train, y_train)
        predictions = model.predict(x_test)

        rows.append(
            {
                "model_group": model_group,
                "model": model_name,
                "accuracy": accuracy_score(y_test, predictions),
                "precision": precision_score(y_test, predictions, zero_division=0),
                "recall": recall_score(y_test, predictions, zero_division=0),
                "f1_score": f1_score(y_test, predictions, zero_division=0),
            }
        )

    return rows


def save_metric_table(results_df):
    """성능 결과를 CSV 파일로 저장한다."""
    OUTPUT_DIR.mkdir(exist_ok=True)
    output_path = OUTPUT_DIR / "metrics.csv"

    rounded = results_df.copy()
    metric_columns = ["accuracy", "precision", "recall", "f1_score"]
    rounded[metric_columns] = rounded[metric_columns].round(4)
    rounded.to_csv(output_path, index=False, encoding="utf-8-sig")

    return output_path


def save_visualizations(results_df):
    """matplotlib으로 모델 성능 비교 그래프를 저장한다."""
    OUTPUT_DIR.mkdir(exist_ok=True)
    metric_columns = ["accuracy", "precision", "recall", "f1_score"]
    metric_names = {
        "accuracy": "정확도",
        "precision": "정밀도",
        "recall": "재현율",
        "f1_score": "F1점수",
    }
    model_names = {
        "Logistic Regression": "로지스틱 회귀",
        "Decision Tree": "의사결정나무",
        "Linear SVM": "선형 SVM",
        "KNN": "KNN",
        "Voting Ensemble": "보팅 앙상블",
        "Bagging Ensemble": "배깅 앙상블",
        "Random Forest": "랜덤 포레스트",
        "Stacking Ensemble": "스태킹 앙상블",
    }

    # Windows에서 한글이 깨지지 않도록 맑은 고딕을 사용한다.
    plt.rcParams["font.family"] = "Malgun Gothic"
    plt.rcParams["axes.unicode_minus"] = False

    x_positions = np.arange(len(results_df))
    bar_width = 0.2
    lower_limit = max(0.0, results_df[metric_columns].min().min() - 0.05)

    plt.figure(figsize=(13, 7))
    for index, metric in enumerate(metric_columns):
        plt.bar(
            x_positions + (index - 1.5) * bar_width,
            results_df[metric],
            width=bar_width,
            label=metric_names[metric],
        )

    korean_model_labels = results_df["model"].map(model_names).fillna(results_df["model"])
    plt.xticks(x_positions, korean_model_labels, rotation=35, ha="right")
    plt.ylim(lower_limit, 1.01)
    plt.ylabel("점수")
    plt.title("따릉이 수요 분류 모델별 성능 비교")
    plt.legend()
    plt.tight_layout()

    comparison_path = OUTPUT_DIR / "model_metric_comparison.png"
    plt.savefig(comparison_path, dpi=160)
    plt.close()

    mean_scores = (
        results_df.groupby("model_group")[metric_columns]
        .mean()
        .reindex(["Single", "Ensemble"])
        .reset_index()
    )
    mean_lower_limit = max(0.0, mean_scores[metric_columns].min().min() - 0.05)

    plt.figure(figsize=(8, 5))
    x_positions = np.arange(len(mean_scores))
    for index, metric in enumerate(metric_columns):
        plt.bar(
            x_positions + (index - 1.5) * bar_width,
            mean_scores[metric],
            width=bar_width,
            label=metric_names[metric],
        )

    group_labels = mean_scores["model_group"].replace(
        {
            "Single": "단일 분류기",
            "Ensemble": "앙상블 분류기",
        }
    )
    plt.xticks(x_positions, group_labels)
    plt.ylim(mean_lower_limit, 1.01)
    plt.ylabel("평균 점수")
    plt.title("단일 분류기와 앙상블 분류기 평균 성능 비교")
    plt.legend()
    plt.tight_layout()

    group_path = OUTPUT_DIR / "single_vs_ensemble_average.png"
    plt.savefig(group_path, dpi=160)
    plt.close()

    return comparison_path, group_path


def dataframe_to_markdown(dataframe, include_index=True):
    """추가 패키지 없이 DataFrame을 Markdown 표 문자열로 변환한다."""
    display_df = dataframe.copy()

    if include_index:
        display_df = display_df.reset_index()
        display_df = display_df.rename(columns={"index": ""})

    headers = [str(column) for column in display_df.columns]
    rows = display_df.astype(str).values.tolist()
    alignments = ["---"] * len(headers)

    table_lines = [
        "| " + " | ".join(headers) + " |",
        "| " + " | ".join(alignments) + " |",
    ]
    for row in rows:
        table_lines.append("| " + " | ".join(row) + " |")

    return "\n".join(table_lines)


def build_report(results_df, target_names, selected_features, feature_preview, feature_descriptions, image_paths, metadata):
    """실험 과정과 결과를 제출용 보고서 Markdown으로 저장한다."""
    metric_columns = ["accuracy", "precision", "recall", "f1_score"]
    best_row = results_df.sort_values("f1_score", ascending=False).iloc[0]
    single_mean = results_df[results_df["model_group"] == "Single"][metric_columns].mean()
    ensemble_mean = results_df[results_df["model_group"] == "Ensemble"][metric_columns].mean()
    improvement = ensemble_mean - single_mean
    f1_direction = "높았다" if improvement["f1_score"] >= 0 else "낮았다"
    recall_direction = "높았다" if improvement["recall"] >= 0 else "낮았다"

    metrics_markdown = results_df.copy()
    metrics_markdown[metric_columns] = metrics_markdown[metric_columns].round(4)
    selected_feature_lines = "\n".join(
        [f"- `{feature}`: {feature_descriptions[feature]}" for feature in selected_features]
    )

    report = f"""# 머신러닝 분류기 앙상블 기법 비교 보고서

## 1. 실험 개요

- 데이터셋: 서울 열린데이터광장 `서울시 공공자전거 따릉이 대여소별 이용정보(월별)`
- 공식 출처: {metadata["source_page_url"]}
- 사용 파일: `{metadata["source_file_name"]}`
- 원본 저장 파일: `{metadata["raw_path"].as_posix()}`
- 모델용 저장 파일: `{metadata["model_dataset_path"].as_posix()}`
- 샘플 수: {metadata["sample_count"]}개
- 모델 입력 특징 수: {metadata["feature_count"]}개
- 문제 유형: 이진 분류
- 클래스: `{target_names[0]}`, `{target_names[1]}`
- 학습/평가 분리: train 80%, test 20%, stratify 적용
- 필수 활용 패키지: `sklearn`, `numpy`, `pandas`, `matplotlib`

월간 대여건수가 전체 데이터의 상위 30% 이상이면 `{target_names[1]}`, 나머지는 `{target_names[0]}`로 라벨링하였다.
이번 실험에서 수요 높음 기준 대여건수는 {metadata["demand_threshold"]:.1f}건 이상이다.

## 2. 사용한 데이터 특징

대표 특징 3가지는 다음과 같다.

{selected_feature_lines}

모델에는 `자치구`, `대여소번호`, `기준연도`, `기준월`을 사용했다.
`자치구`와 `대여소번호`는 범주형 변수이므로 원-핫 인코딩했고, `기준연도`와 `기준월`은 표준화했다.

숫자 특징 요약 통계:

{dataframe_to_markdown(feature_preview)}

## 3. 사용한 분류기와 앙상블 기법

결합하지 않은 단일 분류기:

- Logistic Regression
- Decision Tree
- Linear SVM
- KNN

구현한 앙상블 기법:

- Voting Ensemble: 여러 분류기의 예측을 다수결로 결합
- Bagging Ensemble: bootstrap 표본으로 여러 의사결정나무를 학습해 결합
- Random Forest: 여러 의사결정나무가 서로 다른 데이터/특징 조합을 보며 학습
- Stacking Ensemble: 기본 분류기의 예측 결과를 최종 분류기가 다시 학습해 결합

## 4. 성능지표 비교

{dataframe_to_markdown(metrics_markdown, include_index=False)}

## 5. 단일 분류기 평균과 앙상블 평균 비교

| 구분 | 정확도 | 정밀도 | 재현율 | F1점수 |
|---|---:|---:|---:|---:|
| 단일 분류기 평균 | {single_mean["accuracy"]:.4f} | {single_mean["precision"]:.4f} | {single_mean["recall"]:.4f} | {single_mean["f1_score"]:.4f} |
| 앙상블 평균 | {ensemble_mean["accuracy"]:.4f} | {ensemble_mean["precision"]:.4f} | {ensemble_mean["recall"]:.4f} | {ensemble_mean["f1_score"]:.4f} |
| 앙상블 - 단일 | {improvement["accuracy"]:.4f} | {improvement["precision"]:.4f} | {improvement["recall"]:.4f} | {improvement["f1_score"]:.4f} |

## 6. 결과 해석

가장 높은 F1점수를 보인 모델은 `{best_row["model"]}`이며, F1점수는 {best_row["f1_score"]:.4f}이다.
이번 따릉이 데이터 분할에서는 앙상블 평균 F1점수가 단일 분류기 평균보다 {abs(improvement["f1_score"]):.4f}만큼 {f1_direction}.
앙상블 평균 재현율은 단일 분류기 평균보다 {abs(improvement["recall"]):.4f}만큼 {recall_direction}.
수요 등급 분포는 `{target_names[0]}` {metadata["normal_count"]}개, `{target_names[1]}` {metadata["high_count"]}개이다.

## 7. matplotlib 시각화 결과

![모델별 성능 비교]({image_paths[0].as_posix()})

![단일/앙상블 평균 비교]({image_paths[1].as_posix()})
"""

    report_path = Path("report.md")
    report_path.write_text(report, encoding="utf-8")

    return report_path


def main():
    """전체 실험 흐름을 실행한다."""
    features, target, target_names, selected_features, feature_preview, feature_descriptions, metadata = load_dataset()

    x_train, x_test, y_train, y_test = train_test_split(
        features,
        target,
        test_size=0.2,
        random_state=RANDOM_STATE,
        stratify=target,
    )

    single_models, ensemble_models = make_models()

    result_rows = []
    result_rows.extend(evaluate_models(single_models, x_train, x_test, y_train, y_test, "Single"))
    result_rows.extend(evaluate_models(ensemble_models, x_train, x_test, y_train, y_test, "Ensemble"))

    results_df = pd.DataFrame(result_rows)
    metric_columns = ["accuracy", "precision", "recall", "f1_score"]
    results_df = results_df.sort_values(["model_group", "f1_score"], ascending=[False, False])

    metrics_path = save_metric_table(results_df)
    image_paths = save_visualizations(results_df)
    report_path = build_report(
        results_df,
        target_names,
        selected_features,
        feature_preview,
        feature_descriptions,
        image_paths,
        metadata,
    )

    print("실험이 완료되었습니다.")
    print(f"공식 데이터 출처: {metadata['source_page_url']}")
    print(f"사용 파일: {metadata['source_file_name']}")
    print(f"원본 데이터: {metadata['raw_path']}")
    print(f"모델용 데이터: {metadata['model_dataset_path']}")
    print(f"수요 높음 기준: 대여건수 {metadata['demand_threshold']:.1f}건 이상")
    print(f"성능표: {metrics_path}")
    print(f"그래프 1: {image_paths[0]}")
    print(f"그래프 2: {image_paths[1]}")
    print(f"보고서: {report_path}")
    print()
    print(results_df[["model_group", "model", *metric_columns]].round(4).to_string(index=False))


if __name__ == "__main__":
    main()
