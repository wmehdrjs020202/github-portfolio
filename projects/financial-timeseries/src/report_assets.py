"""저장된 CSV에서 보고서용 그림과 표를 만듭니다. 학습·선택은 실행하지 않습니다."""

import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
import pandas as pd

ASSETS = ("NVDA", "GOLD", "BTC")
MODELS = ("SimpleRNN", "LSTM", "GRU", "LinearRegression")
MANIFEST_COLUMNS = ["number", "type", "filename", "title_ko", "caption_ko", "source_csv", "report_section", "notes"]


def true_values(series):
    return series.astype(str).str.lower().eq("true")


def require(frame, columns):
    if frame.empty or not set(columns) <= set(frame):
        raise ValueError("자료 없음 또는 필수 열 누락: " + ", ".join(columns))


def asset_rows(frame, asset):
    return frame.loc[frame.asset == asset].copy() if "asset" in frame else pd.DataFrame()


def representative_predictions(predictions, selected, asset):
    """Report에 기록된 대표 seed와 experiment_id만 사용합니다."""
    choices = asset_rows(selected, asset)
    require(choices, ["model", "experiment_id", "representative_seed"])
    require(predictions, ["date", "asset", "model", "experiment_id", "seed", "actual", "predicted", "naive", "split"])
    if choices.model.duplicated().any():
        raise ValueError("모델별 선택 행 중복")
    blocks = []
    for row in choices.itertuples():
        group = predictions.loc[(predictions.asset == asset) & (predictions.model == row.model)
                                & (predictions.experiment_id == row.experiment_id)
                                & (predictions.seed == row.representative_seed) & (predictions.split == "test")].copy()
        if group.date.duplicated().any():
            raise ValueError("대표 seed의 Test 날짜 중복")
        blocks.append(group)
    frame = pd.concat(blocks, ignore_index=True)
    require(frame, ["date"])
    frame["date"] = pd.to_datetime(frame.date)
    if frame.groupby("date")[["actual", "naive"]].nunique().gt(1).any().any():
        raise ValueError("같은 Test 날짜의 Actual/Naive 값 불일치")
    return frame.sort_values("date")


class AssetExport:
    def __init__(self, output, folders):
        self.output = Path(output).resolve()
        self.folders = {key: Path(value).resolve() for key, value in folders.items() if value is not None}
        self.entries, self.sources, self.metadata = [], {}, {}
        self.tables = {}
        if self.output.exists():
            raise FileExistsError(f"이미 존재하는 폴더입니다. 새 이름을 사용하세요: {self.output}")
        for key, folder in self.folders.items():
            if not folder.is_dir():
                raise FileNotFoundError(folder)
            if folder == self.output or self.output in folder.parents:
                raise ValueError("출력 폴더는 원본 결과 폴더 또는 상위 폴더일 수 없습니다.")
            manifest = folder / "manifest.json"
            if manifest.exists():
                self.metadata[key] = json.loads(manifest.read_text(encoding="utf-8-sig"))
        self.check_sources()
        self.output.mkdir(parents=True, exist_ok=False)
        for name in ("figures", "tables", "manifest", "raw_results"):
            (self.output / name).mkdir()
        for key, folder in self.folders.items():
            paths = sorted(set(folder.glob("*.csv")) | set((folder / "details").glob("*.csv")))
            paths += [p for p in (folder / "manifest.json", folder / "details/config.json") if p.is_file()]
            for path in paths:
                self.copy_source(path, Path(key) / path.relative_to(folder))

    def check_sources(self):
        report = self.folders.get("report")
        expected = None
        if report and (report / "selected_models.csv").exists():
            expected = hashlib.sha256((report / "selected_models.csv").read_bytes()).hexdigest()
            recorded = self.metadata.get("report", {}).get("selection_sha256")
            if recorded and recorded != expected:
                raise ValueError("Report selected_models.csv 해시 불일치")
        for key, field in (("robustness", "source_selection_sha256"), ("forecast", "selection_sha256")):
            if key not in self.folders:
                continue
            recorded = self.metadata.get(key, {}).get(field)
            if expected is not None and recorded != expected:
                raise ValueError(f"{key}: 동일한 Report의 결과인지 확인할 수 없습니다.")
            if expected is None:
                expected = recorded
        if "report" in self.metadata and "robustness" in self.metadata:
            a = self.metadata["report"].get("mode") == "test"
            b = self.metadata["robustness"].get("mode") == "test"
            if a != b:
                raise ValueError("합성 결과와 실제 결과를 함께 사용할 수 없습니다.")

    def copy_source(self, path, relative):
        content = path.read_bytes()
        target = self.output / "raw_results" / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(content)
        self.sources[str(path)] = {"source_path": str(path), "snapshot": str(target.relative_to(self.output)),
                                   "sha256": hashlib.sha256(content).hexdigest()}
        return target

    def read(self, key, filename):
        path = self.output / "raw_results" / key / filename
        if not path.exists():
            return pd.DataFrame()
        try:
            return pd.read_csv(path)
        except pd.errors.EmptyDataError:
            return pd.DataFrame()

    def entry(self, number, kind, filename, title, caption, sources, section, notes=""):
        self.entries.append(dict(zip(MANIFEST_COLUMNS, (number, kind, filename, title, caption, sources, section, notes))))

    def table(self, number, name, frame, sources, title, notes=""):
        filename = f"table{number:02d}_{name}.csv"
        frame.to_csv(self.output / "tables" / filename, index=False, encoding="utf-8-sig",
                     float_format="%.2f" if number == 10 else "%.6g")
        self.tables[name] = frame
        if frame.empty:
            notes = (notes + "; 자료 없음: 헤더만 저장").strip("; ")
        self.entry(f"table{number:02d}", "table", f"tables/{filename}", title, title,
                   sources, "4. 실험 결과" if number > 2 else "3. 데이터와 실험 설정", notes)

    def figure(self, number, name, title, caption, sources, draw, notes=""):
        import matplotlib.pyplot as plt
        stem = f"fig{number:02d}_{name}"
        fig = None
        try:
            with plt.rc_context({"font.size": 10, "axes.spines.top": False, "axes.spines.right": False}):
                fig = draw()
                for extension in ("png", "svg"):
                    filename = f"figures/{stem}.{extension}"
                    fig.savefig(self.output / filename, dpi=300, bbox_inches="tight")
                    self.entry(f"fig{number:02d}", "figure", filename, title, caption, sources, "4. 실험 결과", notes)
        except (ValueError, KeyError) as exc:
            self.entry(f"fig{number:02d}", "figure", "", title, caption, sources, "4. 실험 결과",
                       f"생성 생략 ({stem}): {exc}")
        finally:
            if fig is not None:
                plt.close(fig)

    def finish(self):
        for record in self.sources.values():
            if hashlib.sha256(Path(record["source_path"]).read_bytes()).hexdigest() != record["sha256"]:
                raise RuntimeError("내보내기 도중 원본 파일이 변경되었습니다: " + record["source_path"])
        pd.DataFrame(self.entries, columns=MANIFEST_COLUMNS).sort_values(["number", "filename"]).to_csv(
            self.output / "manifest/report_asset_manifest.csv", index=False, encoding="utf-8-sig")
        pd.DataFrame(self.sources.values(), columns=["source_path", "snapshot", "sha256"]).to_csv(
            self.output / "manifest/source_files.csv", index=False, encoding="utf-8-sig")
        return self.output


def make_tables(export):
    read = export.read
    audit, selected = read("report", "data_check.csv"), read("report", "selected_models.csv")
    feature = read("report", "feature_compare.csv")
    config = export.metadata.get("report", {}).get("config", {})
    raw_config = export.output / "raw_results/report/details/config.json"
    candidates = json.loads(raw_config.read_text(encoding="utf-8-sig")).get("candidates", {}) if raw_config.exists() else {}
    dataset = []
    for asset in ASSETS:
        rows, comparisons = asset_rows(audit, asset), asset_rows(feature, asset)
        if rows.empty:
            continue
        row = rows.iloc[0]
        available = comparisons.loc[comparisons.status == "ok", "features"].unique().tolist() if "status" in comparisons else []
        ok_assets = set(audit.loc[audit.status == "ok", "asset"]) if "status" in audit else set()
        dataset.append({"asset": asset, "start_date": row.get("first_date"), "end_date": row.get("last_date"),
                        "row_count": row.get("row_count", row.get("rows")),
                        "feature_sets_available": ";".join(sorted(available)),
                        "related_assets_available": ";".join(a for a in candidates.get(asset, []) if a in ok_assets)})
    export.table(1, "dataset_summary", pd.DataFrame(dataset, columns=["asset", "start_date", "end_date", "row_count",
                 "feature_sets_available", "related_assets_available"]), "report/data_check.csv;report/feature_compare.csv;report/details/config.json",
                 "데이터 요약", "feature는 실행 성공 조건 기준이며 selection 적격 여부와 다름. 빈 목록은 기록에서 확인되지 않음.")
    columns = ["asset", "model", "experiment_id", "hidden_size", "num_layers", "learning_rate", "batch_size", "epochs", "patience"]
    settings = selected.reindex(columns=columns).copy()
    settings["seeds"] = [json.dumps(sorted(int(seed) for seed in json.loads(row["best_epochs_json"])))
                         if pd.notna(row.get("best_epochs_json")) else
                         json.dumps([0] if row["model"] == "LinearRegression" else config.get("seeds", []))
                         for _, row in selected.iterrows()]
    for column in columns[3:]:
        settings.loc[settings.model == "LinearRegression", column] = np.nan
    export.table(2, "model_settings", settings, "report/selected_models.csv;report/manifest.json", "선택된 모델별 설정",
                 "asset·experiment_id별 설정. LinearRegression의 신경망 학습 설정은 해당 없음. epochs는 상한.")
    scores = read("report", "model_scores.csv")
    result = selected.rename(columns={"model": "selected_model", "features": "feature_set", "related": "related_assets",
                                      "history_years": "history", "MAE_mean": "validation_MAE"}).copy()
    result["test_MAE"] = np.nan
    if {"split", "experiment_id", "MAE_mean"} <= set(scores):
        test = scores.loc[scores.split == "test"]
        if test.experiment_id.duplicated().any():
            raise ValueError("동일 experiment_id의 Test 성적 중복")
        if "experiment_id" in result:
            result["test_MAE"] = result.experiment_id.map(test.set_index("experiment_id").MAE_mean)
    export.table(3, "selected_models", result.reindex(columns=["asset", "selected_model", "feature_set", "related_assets", "lookback",
                 "history", "validation_MAE", "test_MAE", "selected_final", "experiment_id", "selection_eligible"]),
                 "report/selected_models.csv;report/model_scores.csv", "모델별 고정 선택", "selected_final=True가 공식 종목별 최종 모델.")
    export.table(4, "model_scores", scores if len(scores.columns) else pd.DataFrame(columns=["asset", "model", "split", "MAE_mean"]),
                 "report/model_scores.csv", "종목·모델·조건별 성능", "Validation/Test 및 experiment_id를 구분. 조건 간 평균을 내지 않음.")
    for number, name, title in [(5, "feature_compare", "Feature 비교"), (6, "related_compare", "관련 종목 비교"),
                                (7, "lookback_compare", "입력 길이 비교"), (8, "history_compare", "학습 기간 비교")]:
        frame = read("report", name + ".csv")
        export.table(number, name, frame if len(frame.columns) else pd.DataFrame(columns=["asset", "model", "condition", "MAE_mean"]),
                     f"report/{name}.csv", title, "Validation 성적. 기존 coverage·selection_eligible·실행 상태를 유지.")
    robust = read("robustness", "robust_selected_models.csv")
    summary = robust.rename(columns={"original_model": "official_method", "robust_model": "robust_method",
                                     "naive_walkforward_MAE": "naive_MAE", "ensemble_type": "best_ensemble"}).copy()
    if "components_json" in summary:
        summary["best_alpha"] = summary.components_json.map(lambda text: json.dumps([
            {"model": x["trial"]["model"], "alpha": x["alpha"]} for x in json.loads(text)]))
    export.table(9, "robustness_summary", summary.reindex(columns=["asset", "official_method", "robust_method", "walkforward_MAE",
                 "naive_MAE", "folds_beating_naive", "best_alpha", "best_ensemble", "components_json", "selection_reason"]),
                 "robustness/robust_selected_models.csv", "Robustness 요약", "과거 fold 탐색 성적. alpha는 조합 구성원별 값.")
    official, alternate = read("forecast", "final_predictions_1014.csv"), read("forecast", "robust_predictions_1014.csv")
    rows = []
    for asset in ASSETS:
        row = {"asset": asset}
        for name, frame in (("official", official), ("robust", alternate)):
            group = asset_rows(frame, asset)
            if len(group) > 1:
                raise ValueError(f"{name} forecast의 {asset} 행 중복")
            r = group.iloc[0] if len(group) else pd.Series(dtype=object)
            value = pd.to_numeric(r.get("predicted_close", np.nan), errors="coerce")
            row[f"{name}_prediction"] = value if r.get("status") == "ok" and np.isfinite(value) else np.nan
            row[f"{name}_status"] = r.get("status", "missing_source")
            row[f"{name}_reason"] = r.get("reason", "")
        row["final_selected_prediction"] = row["official_prediction"]
        row["selection_reason"] = "기존 공식 final_predictions 값 유지; 새 선택 없음" if np.isfinite(row["official_prediction"]) else "공식 예측값 없음; 새 선택 없음"
        rows.append(row)
    export.table(10, "final_predictions", pd.DataFrame(rows), "forecast/final_predictions_1014.csv;forecast/robust_predictions_1014.csv",
                 "공식·Robust 예측값", "final_selected_prediction은 기존 공식 결과를 복사. robust로 자동 변경하지 않음.")


def plot_comparison(frame, asset, label, value="MAE_mean", title="Validation MAE", group="model"):
    import matplotlib.pyplot as plt
    frame = asset_rows(frame, asset)
    require(frame, [label, value])
    groups = list(frame.groupby(group, sort=False)) if group in frame else [(asset, frame)]
    if not pd.to_numeric(frame[value], errors="coerce").notna().any():
        raise ValueError("사용 가능한 성적 없음")
    fig, axes = plt.subplots(len(groups), 1, figsize=(9, max(3, 2.6 * len(groups))), squeeze=False, layout="constrained")
    for ax, (model, rows) in zip(axes.flat, groups):
        rows = rows.copy()
        labels = rows[label].astype(str)
        if label == "condition" and "stage" in rows and rows.stage.nunique() > 1:
            labels = rows.stage.str.replace("related_", "", regex=False) + ":" + labels
        values = pd.to_numeric(rows[value], errors="coerce").to_numpy()
        bars = ax.bar(np.arange(len(rows)), values, color="#377eb8")
        ax.bar_label(bars, labels=[f"{v:.3f}" if np.isfinite(v) else "" for v in values], padding=3, fontsize=8)
        ax.margins(y=.18)
        eligible = true_values(rows.selection_eligible).to_numpy() if "selection_eligible" in rows else np.ones(len(rows), dtype=bool)
        for i, (bar, valid) in enumerate(zip(bars, eligible)):
            if not valid:
                bar.set_hatch("///")
                bar.set_alpha(.45)
            if not np.isfinite(values[i]):
                ax.text(i, 0, str(rows.iloc[i].get("status", "N/A")), rotation=90, va="bottom", fontsize=7)
        ax.set_xticks(np.arange(len(rows)), labels, rotation=25, ha="right")
        ax.set_title(str(model))
        ax.set_ylabel("MAE (USD)")
        ax.grid(axis="y", alpha=.2)
    fig.suptitle(f"{asset} | {title}\nHatched: selection ineligible; missing bars: unavailable")
    return fig


def make_figures(export, data_folder):
    import matplotlib.pyplot as plt
    read = export.read
    selected = read("report", "selected_models.csv")
    predictions = read("report", "test_predictions.csv")
    config = export.metadata.get("report", {}).get("config", {})
    audit = read("report", "data_check.csv")
    for index, asset in enumerate(ASSETS):
        def split_plot(asset=asset):
            from data import load_csv
            rows = asset_rows(audit, asset)
            require(rows, ["sha256", "file"])
            if data_folder is None:
                raise ValueError("전체 가격 CSV 미지정. data_check만으로 가격을 복원하지 않음")
            row = rows.iloc[0]
            candidates = [p for p in Path(data_folder).rglob("*.csv") if p.name == row.file]
            matches = [p for p in candidates if hashlib.sha256(p.read_bytes()).hexdigest() == row.sha256]
            if not matches:
                raise ValueError("Report 입력 SHA256과 일치하는 원본 가격 CSV 없음")
            path = export.copy_source(matches[0], Path("inputs") / f"{asset}.csv")
            for key in ("train_end", "validation_start", "test_start", "cutoff"):
                if key not in config:
                    raise ValueError("기록된 분할 날짜 없음: " + key)
            frame, _ = load_csv(path, cutoff=config["cutoff"])
            fig, ax = plt.subplots(figsize=(10, 4), layout="constrained")
            ax.plot(frame.index, frame.close, color="#333333", lw=1, label="Close")
            dates = [frame.index[0], pd.Timestamp(config["validation_start"]), pd.Timestamp(config["test_start"]), pd.Timestamp(config["cutoff"])]
            for start, end, name, color in zip(dates[:-1], dates[1:], ("Train", "Validation", "Test"), ("#b3cde3", "#fed9a6", "#ccebc5")):
                ax.axvspan(start, end, color=color, alpha=.55, label=name)
            ax.set(title=f"{asset} | Full price and data split", ylabel="Close (USD)", xlabel="Date")
            ax.legend(loc="upper left", ncol=4)
            return fig
        export.figure(index + 1, f"data_split_{asset.lower()}", f"{asset} 데이터 구간 분할", "전체 가격과 학습·검증·테스트 구간.",
                      f"report/data_check.csv;inputs/{asset}.csv;report/manifest.json", split_plot,
                      "원본 SHA256 확인 후 사용. 전체 가격 범위이며 실제 학습 길이는 조건별 history를 따름.")
        for error, offset in ((False, 4), (True, 7)):
            def test_plot(asset=asset, error=error):
                import matplotlib.dates as mdates
                frame = representative_predictions(predictions, selected, asset)
                base = frame.drop_duplicates("date").set_index("date").sort_index()
                fig, ax = plt.subplots(figsize=(10, 4.5), layout="constrained")
                if not error:
                    ax.plot(base.index, base.actual, color="black", lw=2, label="Actual")
                for model in MODELS:
                    rows = frame.loc[frame.model == model].set_index("date").reindex(base.index)
                    if rows.predicted.notna().any():
                        y = (rows.predicted - rows.actual).abs() if error else rows.predicted
                        ax.plot(base.index, y, marker=".", label="Linear" if model == "LinearRegression" else model)
                ax.plot(base.index, (base.naive - base.actual).abs() if error else base.naive, ls="--", color="#888888", label="Naive")
                locator = mdates.AutoDateLocator(minticks=4, maxticks=7)
                ax.xaxis.set_major_locator(locator)
                ax.xaxis.set_major_formatter(mdates.ConciseDateFormatter(locator))
                ax.set(title=f"{asset} | Test {'absolute error' if error else 'actual vs prediction'} | representative seeds",
                       ylabel="Absolute error (USD)" if error else "Close (USD)", xlabel="Date")
                ax.legend(ncol=3)
                ax.grid(alpha=.2)
                return fig
            export.figure(index + offset, f"{'test_error' if error else 'test_pred'}_{asset.lower()}",
                          f"{asset} Test {'절대오차' if error else '실제값·예측값'}", "기록된 대표 seed의 Test 예측과 Naive 비교.",
                          "report/test_predictions.csv;report/selected_models.csv", test_plot,
                          "대표 seed는 selected_models의 값. 누락 날짜는 보간하지 않음. 성적표의 seed 평균 MAE와 구분.")
        for start, name, label, title in [(10, "feature", "condition", "Feature"), (13, "related", "condition", "Related assets"),
                                          (16, "lookback", "condition", "Lookback"), (19, "history", "condition", "History length")]:
            export.figure(start + index, f"{name}_{asset.lower()}", f"{asset} {title} 비교", "조건별 Validation MAE. 사선 막대는 선택 기준 미달.",
                          f"report/{name}_compare.csv", lambda asset=asset, name=name, label=label, title=title:
                          plot_comparison(read("report", f"{name}_compare.csv"), asset, label, title=title),
                          "모델별 비교. Related의 single/breadth 단계 구분. 이미 기록된 선택 상태만 표시.")
        def best_plot(asset=asset):
            frame = asset_rows(export.tables["selected_models"], asset)
            require(frame, ["selected_model", "validation_MAE", "test_MAE"])
            if frame[["validation_MAE", "test_MAE"]].notna().sum().sum() == 0:
                raise ValueError("사용 가능한 성적 없음")
            fig, ax = plt.subplots(figsize=(9, 4), layout="constrained")
            frame.set_index("selected_model")[["validation_MAE", "test_MAE"]].plot.bar(ax=ax, rot=0)
            ax.set(title=f"{asset} | Best per model (frozen Report selection)", ylabel="MAE (USD)", xlabel="Model")
            return fig
        export.figure(22 + index, f"best_model_{asset.lower()}", f"{asset} 모델별 최적 조건 비교", "기존 선택 조건의 Validation·Test MAE.",
                      "report/selected_models.csv;report/model_scores.csv", best_plot, "Test 결과로 재선택하지 않음.")
    folds, calibration = read("robustness", "walkforward_each_fold.csv"), read("robustness", "calibration_compare.csv")
    for index, asset in enumerate(ASSETS):
        def fold_plot(asset=asset, versus=False):
            raw = asset_rows(calibration, asset)
            require(raw, ["alpha", "experiment_id"])
            frame = asset_rows(folds, asset)
            require(frame, ["experiment_id", "model", "fold", "MAE", "naive_MAE"])
            frame = frame.loc[frame.experiment_id.isin(raw.loc[raw.alpha == 1, "experiment_id"])]
            require(frame, ["MAE"])
            if frame.duplicated(["model", "fold"]).any():
                raise ValueError("모델·fold별 후보가 여러 개여서 단일 성적으로 표시할 수 없음")
            fig, ax = plt.subplots(figsize=(9, 4), layout="constrained")
            if versus:
                paired = frame.loc[frame[["MAE", "naive_MAE"]].notna().all(axis=1)]
                if paired.empty:
                    plt.close(fig)
                    raise ValueError("Model/Naive 공통 유효 fold 없음")
                means = paired.groupby("model")[["MAE", "naive_MAE"]].mean()
                means.index = [f"{m}\n(n={len(paired[paired.model == m])})" for m in means.index]
                means.plot.bar(ax=ax, rot=0)
            else:
                for model, group in frame.groupby("model"):
                    group = group.sort_values("fold")
                    ax.plot(group.fold, group.MAE, marker="o", label=model)
                ax.set_xlabel("Fold")
                ax.legend()
            ax.set(title=f"{asset} | Pre-Test walk-forward {'paired model vs naive' if versus else 'fold MAE'} (alpha=1)", ylabel="MAE (USD)")
            return fig
        export.figure(25 + index, f"wf_folds_{asset.lower()}", f"{asset} fold별 MAE", "보정 전 모델의 과거 fold별 MAE.",
                      "robustness/walkforward_each_fold.csv;robustness/calibration_compare.csv", fold_plot)
        export.figure(28 + index, f"wf_naive_{asset.lower()}", f"{asset} 모델·Naive 비교", "동일 모델에서 성적이 모두 있는 fold의 평균 MAE.",
                      "robustness/walkforward_each_fold.csv;robustness/calibration_compare.csv", lambda f=fold_plot: f(versus=True))
        export.figure(31 + index, f"alpha_{asset.lower()}", f"{asset} alpha 비교", "alpha별 과거 fold 평균 MAE.",
                      "robustness/calibration_compare.csv", lambda asset=asset: plot_comparison(calibration, asset, "alpha", "fold_MAE_mean", "Calibration alpha"))
        export.figure(34 + index, f"ensemble_{asset.lower()}", f"{asset} 조합 비교", "기록된 조합별 과거 fold 평균 MAE.",
                      "robustness/ensemble_compare.csv", lambda asset=asset: plot_comparison(read("robustness", "ensemble_compare.csv"), asset,
                          "ensemble_type", "fold_MAE_mean", "Ensemble", group="asset"))
    def forecast_plot():
        frame = export.tables["final_predictions"].set_index("asset")
        values = frame[["official_prediction", "robust_prediction"]]
        if not values.notna().any().any():
            raise ValueError("유효한 실제 Forecast 가격 없음")
        fig, axes = plt.subplots(1, 3, figsize=(12, 4), layout="constrained")
        for asset, ax in zip(ASSETS, axes):
            row = values.loc[asset]
            ax.bar(["Official", "Robust"], row.to_numpy(), color=["#377eb8", "#ff7f00"])
            for x, value in enumerate(row):
                if np.isfinite(value):
                    ax.annotate(f"{value:,.2f}", (x, value), xytext=(0, 4), textcoords="offset points", ha="center")
                else:
                    ax.text(x, 0, "Unavailable", ha="center")
            ax.set(title=asset, ylabel="Predicted close (USD)")
            ax.margins(y=.2)
        return fig
    export.figure(37, "forecast_compare", "공식·Robust 예측 비교", "저장된 Forecast 가격 비교. 빈 항목은 예측 불가 또는 자료 없음.",
                  "forecast/final_predictions_1014.csv;forecast/robust_predictions_1014.csv", forecast_plot)


def generate_report_assets(report_folder=None, robustness_folder=None, forecast_folder=None, output_folder=None, data_folder=None):
    """output_folder 생략 시 가장 마지막 결과 폴더/report_assets에 저장합니다."""
    folders = {"report": report_folder, "robustness": robustness_folder, "forecast": forecast_folder}
    last = forecast_folder or robustness_folder or report_folder
    if last is None:
        raise ValueError("읽을 결과 폴더가 필요합니다.")
    export = AssetExport(output_folder or Path(last) / "report_assets", folders)
    make_tables(export)
    make_figures(export, data_folder)
    result = export.finish()
    figures = sum(e["type"] == "figure" and e["filename"].endswith(".png") for e in export.entries)
    skipped = sum(e["type"] == "figure" and not e["filename"] for e in export.entries)
    print(f"보고서 자료: {result} | 그림 {figures}종, 표 10개, 생략 {skipped}종")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("report", "robustness", "forecast", "output", "data"):
        parser.add_argument(f"--{name}-folder")
    generate_report_assets(**vars(parser.parse_args()))
