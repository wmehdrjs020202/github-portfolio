"""pilot(동작 확인) → report(비교 실험) → forecast_only(최종 예측)의 실행 담당."""
import copy
import hashlib
import importlib.metadata
import json
import os
import platform
import random
import shutil
import time
from dataclasses import asdict, replace
from pathlib import Path

import numpy as np
import pandas as pd
from sklearn.linear_model import LinearRegression
from sklearn.preprocessing import StandardScaler

from data import (
    FEATURE_SETS,
    MODELS,
    SOURCES,
    Config,
    Trial,
    UnavailableData,
    assert_pretest,
    find_csv,
    load_config,
    load_data,
    load_settings,
    make_inputs,
    prepare_data,
    prepare_fold,
    save_data_check,
    walkforward_folds,
)

os.environ.setdefault("CUBLAS_WORKSPACE_CONFIG", ":4096:8")
SCHEMA_VERSION = 3
COMPATIBLE_REPORT_CODE = {
    "data.py": "48877f1f05aeda909e2996bdb36fda06020e4bfa780ecdd1ba1200bb52ed7d0c",
    "experiment.py": "74b2f7ae273dc031d962f1efe5640e929ea906a49afc4e3e23458d9980967e8d",
    "plots.py": "356ec12e921814a77770cfd796c03c3805ba9bd228c632705fb9a0d3afec7be4",
}

# Completed analyses produced before removing the execution clock gate.
COMPATIBLE_REPLAY_CODE = {'data.py': '3346d4cf086a7611a52cd83e7149637e282528b38094fd401bb28e5dc80f210d', 'experiment.py': 'e7fb2873d1f65e87ebf6aca80ef37b7736cd0cb8faa84754b0ae95e30de5200b', 'plots.py': '78043488b24cf20a3d0eb73a8bc59d74eedec7f026540ca48048beee0191cb05'}



def make_model(name, n_features, hidden_size, num_layers=1):
    from torch import nn

    class Regressor(nn.Module):
        def __init__(self):
            super().__init__()
            recurrent = {"SimpleRNN": nn.RNN, "LSTM": nn.LSTM, "GRU": nn.GRU}[name]
            self.recurrent = recurrent(n_features, hidden_size, num_layers=num_layers, batch_first=True)
            self.head = nn.Linear(hidden_size, 1)

        def forward(self, x):
            sequence, _ = self.recurrent(x)
            return self.head(sequence[:, -1, :]).squeeze(-1)

    return Regressor()

def train_model(name, train_data, seed, settings, refit_epochs=None):
    """네 모델의 공통 학습 입구. 선형회귀는 한 번, 신경망은 같은 학습 루프를 씁니다."""
    begin = time.perf_counter()
    train_mask, val_mask = train_data["masks"]["train"], train_data["masks"]["validation"]
    X, y = train_data["X"], train_data["y"]
    if name == "LinearRegression":
        model = LinearRegression().fit(X[train_mask].reshape(train_mask.sum(), -1), y[train_mask])
        return {"model": model, "history": [], "best_epoch": 0,
                "parameters": int(model.coef_.size + 1), "fit_seconds": time.perf_counter() - begin, "device": "cpu"}
    import torch
    from torch.utils.data import DataLoader, TensorDataset
    random.seed(seed)
    np.random.seed(seed)
    torch.manual_seed(seed)
    if torch.cuda.is_available():
        torch.cuda.manual_seed_all(seed)
    torch.backends.cudnn.benchmark = False
    torch.backends.cudnn.deterministic = True
    torch.use_deterministic_algorithms(True, warn_only=True)
    device = ("cuda" if torch.cuda.is_available() else "cpu") if settings.device == "auto" else settings.device
    model = make_model(name, X.shape[-1], settings.hidden_size, settings.num_layers).to(device)
    optimizer = torch.optim.Adam(model.parameters(), lr=settings.learning_rate)
    loss_fn = torch.nn.MSELoss()
    loader = DataLoader(TensorDataset(torch.from_numpy(X[train_mask]), torch.from_numpy(y[train_mask])),
                        batch_size=settings.batch_size, shuffle=False)
    X_val, y_val = torch.from_numpy(X[val_mask]).to(device), torch.from_numpy(y[val_mask]).to(device)
    best_loss, no_improvement, best_epoch, best_state = float("inf"), 0, 0, None
    history = []
    for epoch in range(1, (refit_epochs if refit_epochs is not None else settings.epochs) + 1):
        model.train()
        total = 0.0
        for X_batch, y_batch in loader:
            X_batch, y_batch = X_batch.to(device), y_batch.to(device)
            optimizer.zero_grad()
            loss = loss_fn(model(X_batch), y_batch)
            if not torch.isfinite(loss):
                raise ValueError("Nonfinite training loss")
            loss.backward()
            torch.nn.utils.clip_grad_norm_(model.parameters(), settings.gradient_clip)
            optimizer.step()
            total += float(loss.detach().cpu()) * len(X_batch)
        model.eval()
        with torch.no_grad():
            val_loss = float(loss_fn(model(X_val), y_val).cpu()) if refit_epochs is None else np.nan
        history.append({"epoch": epoch, "train_loss": total / train_mask.sum(), "validation_loss": val_loss})
        if refit_epochs is not None or val_loss < best_loss - 1e-7:
            best_loss, no_improvement, best_epoch = val_loss, 0, epoch
            best_state = copy.deepcopy(model.state_dict())
        else:
            no_improvement += 1
        if no_improvement >= settings.patience:
            break
    if best_state is None:
        raise ValueError("No finite validation loss")
    model.load_state_dict(best_state)
    model.cpu().eval()
    return {"model": model, "history": history, "best_epoch": best_epoch,
            "parameters": sum(p.numel() for p in model.parameters()),
            "fit_seconds": time.perf_counter() - begin, "device": device}

def predict_scaled(model, X):
    if isinstance(model, LinearRegression):
        return model.predict(X.reshape(len(X), -1))
    import torch
    with torch.no_grad():
        return model(torch.from_numpy(np.asarray(X, dtype=np.float32))).cpu().numpy()

def predict_close(run, X, previous):
    scaled_prediction = predict_scaled(run["model"], X)
    returns = run["data"]["target_scaler"].inverse_transform(np.asarray(scaled_prediction).reshape(-1, 1)).ravel()
    with np.errstate(over="ignore"):
        prediction = np.asarray(previous) * np.exp(returns)
    if not np.isfinite(prediction).all() or (prediction <= 0).any():
        raise ValueError("Unstable price forecast; investigate model/data instead of clipping.")
    return prediction

def evaluate(actual, prediction, previous):
    actual, prediction, previous = map(np.asarray, (actual, prediction, previous))
    error = prediction - actual
    baseline_mae = np.abs(previous - actual).mean()
    return {"MAE": float(np.abs(error).mean()), "RMSE": float(np.sqrt(np.square(error).mean())),
            "MAPE_pct": float((np.abs(error) / actual).mean() * 100),
            "direction_accuracy_pct": float((np.sign(prediction - previous) == np.sign(actual - previous)).mean() * 100),
            "improvement_vs_naive_pct": float((1 - np.abs(error).mean() / baseline_mae) * 100) if baseline_mae else np.nan}

def future_dates(asset, last_date, target_date):
    import pandas_market_calendars as mcal
    start = pd.Timestamp(last_date) + pd.Timedelta(days=1)
    end = pd.Timestamp(target_date)
    if start > end:
        raise ValueError("Target must be strictly after the last observed price")
    if asset == "BTC":
        result = pd.date_range(start, end, freq="D")
    else:
        calendar = mcal.get_calendar({"NVDA": "NASDAQ", "GOLD": "CMEGlobex_Gold"}[asset])
        result = calendar.schedule(start_date=start, end_date=end).index.tz_localize(None)
    if not len(result) or result[-1] != end:
        raise ValueError("Target is not a session date for the selected calendar")
    return result


STAGE_TABLES = {
    "feature": "feature_compare.csv", "related_single": "details/related_single.csv",
    "related_breadth": "related_compare.csv", "lookback": "lookback_compare.csv",
    "history": "history_compare.csv", "refinement": "details/hyperparameters.csv",
}


def write_json(path, value):
    Path(path).write_text(json.dumps(value, ensure_ascii=False, indent=2, default=str), encoding="utf-8")


def file_hash(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def code_hash(path):
    # Ignore platform line endings only; every other source-text change invalidates the report.
    return hashlib.sha256(Path(path).read_text(encoding="utf-8").encode("utf-8")).hexdigest()


def trial_info(trial):
    return {**asdict(trial), "related": json.dumps(list(trial.related)), "experiment_id": trial.id,
            "configuration_json": json.dumps(asdict(trial), sort_keys=True)}


def load_trial(text):
    params = json.loads(text)
    params["related"] = tuple(params["related"])
    return Trial(**params)


def validation_eligibility(total, usable, settings):
    """학습 가능 여부와 별개로 Validation 관측 수만으로 선택 자격을 계산합니다."""
    coverage = usable / total if total else 0.0
    eligible = bool(usable >= settings.minimum_validation_samples and coverage >= settings.minimum_validation_coverage)
    return {"validation_total_samples": int(total), "validation_usable_samples": int(usable),
            "validation_coverage_pct": coverage * 100, "selection_eligible": eligible,
            "selection_reason": "" if eligible else "insufficient_validation_coverage"}


def selection_candidate(row):
    # Missing eligibility is never permission to select (including legacy rows).
    return (row.get("status") == "ok" and row.get("selection_eligible") is True
            and np.isfinite(row.get("MAE_mean", np.nan)))


def choose_best(records):
    eligible = [r for r in records if selection_candidate(r)]
    if not eligible:
        raise UnavailableData("No eligible validation condition; inspect selection_reason and validation coverage")
    # Exact MAE ties prefer the earlier incumbent, never RMSE or Test.
    return min(eligible, key=lambda row: row["MAE_mean"])


def save_run(run, folder):
    folder.mkdir(parents=True, exist_ok=True)
    if run["name"] == "LinearRegression":
        np.savez(folder / "linear_weights.npz", coef=run["model"].coef_, intercept=run["model"].intercept_)
    else:
        import torch
        torch.save(run["model"].state_dict(), folder / "weights.pt")
    prepared_data = run["data"]
    np.savez(folder / "scalers.npz", x_mean=prepared_data["input_scaler"].mean_, x_scale=prepared_data["input_scaler"].scale_,
             y_mean=prepared_data["target_scaler"].mean_, y_scale=prepared_data["target_scaler"].scale_)
    pd.DataFrame(run["history"], columns=["epoch", "train_loss", "validation_loss"]).to_csv(folder / "loss.csv", index=False)
    meta = {"trial": asdict(run["trial"]), "name": run["name"], "seed": run["seed"],
            "best_epoch": run["best_epoch"], "parameters": run["parameters"], "device": run["device"],
            "fit_seconds": run["fit_seconds"], "columns": prepared_data["columns"],
            "train_start": prepared_data["train_start"], "train_end": prepared_data["train_end"],
            "scaler_first_date": prepared_data["scaler_first_date"], "scaler_last_date": prepared_data["scaler_last_date"]}
    write_json(folder / "metadata.json", meta)


def load_run(folder):
    folder = Path(folder)
    meta = json.loads((folder / "metadata.json").read_text(encoding="utf-8"))
    trial = load_trial(json.dumps(meta["trial"]))
    scalers = np.load(folder / "scalers.npz", allow_pickle=False)
    input_scaler, target_scaler = StandardScaler(), StandardScaler()
    for scaler, prefix in ((input_scaler, "x"), (target_scaler, "y")):
        scaler.mean_, scaler.scale_ = scalers[f"{prefix}_mean"], scalers[f"{prefix}_scale"]
        scaler.var_, scaler.n_features_in_ = scaler.scale_ ** 2, len(scaler.mean_)
    input_scaler.feature_names_in_ = np.asarray(meta["columns"], dtype=object)
    if trial.model == "LinearRegression":
        state = np.load(folder / "linear_weights.npz", allow_pickle=False)
        model = LinearRegression()
        model.coef_, model.intercept_ = state["coef"], state["intercept"].item()
        model.n_features_in_ = model.coef_.size
    else:
        import torch
        model = make_model(trial.model, len(meta["columns"]), trial.hidden_size, trial.num_layers)
        model.load_state_dict(torch.load(folder / "weights.pt", map_location="cpu", weights_only=True))
        model.eval()
    return {**meta, "trial": trial, "model": model,
            "data": {"input_scaler": input_scaler, "target_scaler": target_scaler, "columns": meta["columns"]}}






def aggregate_runs(rows):
    if not rows:
        return {}
    output = {"n_runs": len(rows), "parameters": rows[0]["parameters"]}
    for name in ("MAE", "RMSE", "MAPE_pct", "direction_accuracy_pct", "fit_seconds", "improvement_vs_naive_pct"):
        values = np.asarray([r[name] for r in rows], dtype=float)
        output[f"{name}_mean"] = float(values.mean())
        output[f"{name}_std"] = float(values.std(ddof=1)) if len(values) > 1 else np.nan
    return output


def record_predictions(run, split, experiment_id):
    prepared_data = run["data"]
    split_mask = prepared_data["masks"][split]
    prediction = predict_close(run, prepared_data["X"][split_mask], prepared_data["previous"][split_mask])
    row = {**trial_info(run["trial"]), "split": split, "seed": run["seed"],
           "fit_seconds": run["fit_seconds"], "parameters": run["parameters"], "best_epoch": run["best_epoch"],
           **evaluate(prepared_data["actual"][split_mask], prediction, prepared_data["previous"][split_mask])}
    prediction = pd.DataFrame({"date": prepared_data["dates"][split_mask], "input_end_date": prepared_data["input_end_dates"][split_mask],
                         "actual": prepared_data["actual"][split_mask], "predicted": prediction, "naive": prepared_data["previous"][split_mask],
                         "asset": run["trial"].asset, "model": run["name"], "seed": run["seed"],
                         "experiment_id": experiment_id, "split": split})
    return row, prediction


class Study:
    def __init__(self, prices_by_asset, related_data, settings, config, output):
        self.prices_by_asset, self.related_data, self.settings, self.config, self.output = prices_by_asset, related_data, settings, config, output
        self.cache, self.trials, self.stage_rows = {}, {}, []
        self.scores, self.predictions = [], []
        self.fit_count = 0

    def seeds(self, model):
        return (0,) if model == "LinearRegression" else ((42,) if self.settings.mode == "pilot" else self.settings.seeds)

    def evaluate(self, trial):
        if trial.id in self.cache:
            return self.cache[trial.id]
        self.trials[trial.id] = trial
        base = trial_info(trial)
        eligibility = {"validation_total_samples": np.nan, "validation_usable_samples": np.nan,
                       "validation_coverage_pct": np.nan, "selection_eligible": False,
                       "selection_reason": "run_not_ok"}
        rows, predictions = [], []
        try:
            prepared_data = prepare_data(self.prices_by_asset[trial.asset], trial, self.settings, self.related_data, self.config,
                                         coverage_path=self.output / "details/sample_coverage.csv")
            coverage = prepared_data["sample_coverage"].set_index("split").loc["validation"]
            eligibility = validation_eligibility(coverage.total_samples, coverage.usable_samples, self.settings)
            for seed in self.seeds(trial.model):
                fit = train_model(trial.model, prepared_data, seed, replace(self.settings, **{
                    k: getattr(trial, k) for k in ("hidden_size", "num_layers", "learning_rate", "batch_size", "epochs", "patience", "gradient_clip")}))
                run = {**fit, "trial": trial, "name": trial.model, "seed": seed, "data": prepared_data}
                save_run(run, self.output / "runs" / trial.id / f"seed_{seed}")
                row, prediction = record_predictions(run, "validation", trial.id)
                rows.append(row)
                predictions.append(prediction)
                self.fit_count += 1
            self.scores.extend(rows)
            self.predictions.extend(predictions)
            result = {**base, "status": "ok", "reason": "", **aggregate_runs(rows)}
        except UnavailableData as error:
            result = {**base, "status": "unavailable", "reason": str(error), "MAE_mean": np.nan}
        except (ValueError, FloatingPointError) as error:
            result = {**base, "status": "failed", "reason": str(error), "MAE_mean": np.nan}
        if result["status"] != "ok":
            eligibility.update(selection_eligible=False, selection_reason="run_not_ok")
        result.update(run_status=result["status"], **eligibility)
        self.cache[trial.id] = result
        print(f"{trial.asset} {trial.model} | {trial.features}, R{len(trial.related)}, W{trial.lookback}, {trial.history_years}y | {result['status']} | val MAE={result.get('MAE_mean', np.nan):.5g} | selection={result['selection_eligible']} {result['selection_reason']}", flush=True)
        return result

    def stage(self, name, labelled_trials, baseline_id=None):
        records = []
        for label, trial, status in labelled_trials:
            row = ({**trial_info(trial), "status": status, "reason": status, "MAE_mean": np.nan}
                   if status else self.evaluate(trial).copy())
            if status:
                row.update(run_status=status, selection_eligible=False, selection_reason=status,
                           validation_total_samples=np.nan, validation_usable_samples=np.nan,
                           validation_coverage_pct=np.nan)
            row.update(stage=name, condition=label)
            records.append(row)
        ok = [r for r in records if r["status"] == "ok"]
        chosen = choose_best(ok) if any(selection_candidate(r) for r in ok) else None
        baseline = next((r for r in records if r["experiment_id"] == baseline_id and r["status"] == "ok"), ok[0] if ok else None)
        for row in records:
            row["selected_in_stage"] = chosen is not None and row["experiment_id"] == chosen["experiment_id"] and row["status"] == "ok"
            row["baseline_id"] = baseline["experiment_id"] if baseline else ""
            base_mae = baseline["MAE_mean"] if baseline else np.nan
            row["MAE_delta"] = row.get("MAE_mean", np.nan) - base_mae
            row["improvement_pct"] = (base_mae-row.get("MAE_mean", np.nan))/base_mae*100 if base_mae else np.nan
        if name == "feature":
            self.add_common_validation_scores(records)
            for i, row in enumerate(records):
                prior = records[i-1] if i else None
                comparable = prior is not None and prior["status"] == row["status"] == "ok"
                row["incremental_from"] = prior["condition"] if prior else ""
                row["incremental_MAE_delta"] = row["MAE_mean"]-prior["MAE_mean"] if comparable else np.nan
                row["incremental_improvement_pct"] = ((prior["MAE_mean"]-row["MAE_mean"])/prior["MAE_mean"]*100
                                                        if comparable and prior["MAE_mean"] else np.nan)
        self.stage_rows.extend(records)
        # Persist after every stage; useful evidence if interrupted.
        self.flush()
        return self.trials[chosen["experiment_id"]] if chosen else None, records

    def add_common_validation_scores(self, records):
        """실행 성공 feature들의 공통 Validation MAE를 보조값으로만 저장합니다."""
        groups = {}
        for row in records:
            if row["status"] != "ok":
                continue
            predictions = [p for p in self.predictions if len(p) and
                           p.experiment_id.iloc[0] == row["experiment_id"] and p.split.iloc[0] == "validation"]
            if predictions:
                groups[row["experiment_id"]] = pd.concat(predictions, ignore_index=True)
        date_sets = [set(p.date) for p in groups.values()]
        common_dates = set.intersection(*date_sets) if len(date_sets) >= 2 else set()
        for row in records:
            count = len(common_dates) if row["experiment_id"] in groups else 0
            row.update(common_validation_samples=count, common_validation_mae=np.nan,
                       common_validation_sufficient=False, common_validation_used_for_selection=False)
            if count:
                p = groups[row["experiment_id"]]
                common = p[p.date.isin(common_dates)].copy()
                common["absolute_error"] = (common.actual-common.predicted).abs()
                row["common_validation_mae"] = float(common.groupby("seed").absolute_error.mean().mean())
                row["common_validation_sufficient"] = bool(count >= self.settings.minimum_validation_samples)

    def flush(self):
        (self.output / "details").mkdir(exist_ok=True)
        for stage, filename in STAGE_TABLES.items():
            rows = [r for r in self.stage_rows if r["stage"] == stage]
            pd.DataFrame(rows, columns=None if rows else ["asset", "model", "condition", "status", "reason", "MAE_mean"]).to_csv(self.output / filename, index=False, encoding="utf-8-sig")
        related_rows = [row for row in self.stage_rows if row["stage"] in {"related_single", "related_breadth"}]
        pd.DataFrame(related_rows, columns=None if related_rows else ["asset", "model", "stage", "condition", "status", "reason", "MAE_mean"]).to_csv(self.output / "related_compare.csv", index=False, encoding="utf-8-sig")
        pd.DataFrame(self.scores).to_csv(self.output / "details/scores_each_run.csv", index=False, encoding="utf-8-sig")

    def choose_model(self, asset, model):
        settings = self.settings
        trial = Trial(asset, model, lookback=settings.base_lookback, history_years=settings.base_history_years,
                      hidden_size=settings.hidden_size, num_layers=settings.num_layers, learning_rate=settings.learning_rate,
                      batch_size=settings.batch_size, epochs=min(3, settings.epochs) if settings.mode == "pilot" else settings.epochs,
                      patience=settings.patience, gradient_clip=settings.gradient_clip)
        baseline_id = trial.id
        pilot = settings.mode == "pilot"
        trials = [(f, replace(trial, features=f), "skipped_pilot" if pilot and f not in ("F0_CLOSE", "F3_TECHNICAL") else None) for f in FEATURE_SETS]
        current, _ = self.stage("feature", trials, baseline_id)
        if current is None:
            raise UnavailableData(f"No valid baseline for {asset}/{model}; inspect feature_compare.csv")
        single = [("R0", current, None)]
        names = self.config["candidates"][asset]
        pilot_candidate = next((n for n in names if n in self.related_data), None)
        for candidate in names:
            status = "skipped_missing_data" if candidate not in self.related_data else ("skipped_pilot" if pilot and candidate != pilot_candidate else None)
            single.append((candidate, replace(current, related=(candidate,)), status))
        _, singles = self.stage("related_single", single, current.id)
        ranked = sorted((r for r in singles if r["condition"] != "R0" and selection_candidate(r)), key=lambda r: r["MAE_mean"])
        ranking = [r["condition"] for r in ranked]
        breadth = [("R0", current, None)]
        for count in (1, 3, 5):
            status = None
            if sum(n in self.related_data for n in names) < count:
                status = "skipped_missing_data"
            elif pilot and count > 1:
                status = "skipped_pilot"
            elif len(ranking) < count:
                status = "unavailable"
            # Even skipped R5 is never relabelled R2/R3.
            breadth.append((f"R{count}", replace(current, related=tuple(ranking[:count])), status))
        current, _ = self.stage("related_breadth", breadth, current.id)
        current, _ = self.stage("lookback", [(str(w), replace(current, lookback=w), "skipped_pilot" if pilot and w != settings.base_lookback else None)
                                             for w in settings.lookbacks], current.id)
        current, _ = self.stage("history", [(f"{y}y", replace(current, history_years=y), "skipped_pilot" if pilot and y != settings.base_history_years else None)
                                            for y in settings.history_years], current.id)
        if settings.refine_nn and not pilot and model != "LinearRegression":
            candidates = [("incumbent", current, None), ("hidden_64", replace(current, hidden_size=64), None),
                          ("lr_0.0003", replace(current, learning_rate=.0003), None)]
            current, _ = self.stage("refinement", candidates, current.id)
        else:
            reason = "not_applicable" if model == "LinearRegression" else "skipped_not_requested"
            self.stage("refinement", [("off", current, reason)], current.id)
        return current, baseline_id


def train_correlations(prices_by_asset, related_data, config, settings):
    from data import history_start, merge_related
    rows = []
    for asset, frame in prices_by_asset.items():
        frame = frame.loc[:settings.train_end]
        target = pd.DataFrame({asset: np.log(frame.close).diff()}, index=frame.index)
        available = tuple(n for n in config["candidates"][asset] if n in related_data)
        aligned, _ = merge_related(frame, target, available, related_data, config)
        aligned = aligned.loc[history_start(settings.base_history_years, settings.train_end):settings.train_end]
        for a in aligned:
            for b in aligned:
                pair = aligned[[a, b]].dropna()
                corr = pair.iloc[:, 0].corr(pair.iloc[:, 1]) if len(pair) >= 30 else np.nan
                rows.append({"asset": asset, "row": a, "column": b, "correlation": corr,
                             "n_pairs": len(pair), "start": str(history_start(settings.base_history_years, settings.train_end).date()),
                             "end": settings.train_end, "purpose": "train_only_reference_not_selection_score"})
    return pd.DataFrame(rows)


def placeholder_forecasts(selected, settings, output, status="needs_latest_confirmed_data"):
    records = []
    for row in selected.to_dict("records"):
        records.append({"asset": row["asset"], "model": row["model"], "date": settings.target_date,
                        "experiment_id": row["experiment_id"], "selected_final": row["selected_final"],
                        "predicted_close": np.nan, "status": status})
    future = pd.DataFrame(records)
    future.to_csv(output / "all_predictions_1014.csv", index=False, encoding="utf-8-sig")
    future[future.selected_final].to_csv(output / "final_predictions_1014.csv", index=False, encoding="utf-8-sig")
    return future


def evaluate_test(study, selected, controlled_ids, selection_path):
    # This guard is part of the evaluation API, not merely an ordering comment.
    if not selection_path.is_file():
        raise RuntimeError("Persist selected_models.csv before Test evaluation")
    frozen_hash = file_hash(selection_path)
    ids = list(dict.fromkeys(list(selected.experiment_id) + controlled_ids))
    summaries = []
    for experiment_id in ids:
        trial = study.trials[experiment_id]
        checkpoint = study.output / "runs" / trial.id
        rows = []
        try:
            data = prepare_data(study.prices_by_asset[trial.asset], trial, study.settings, study.related_data, study.config, include_test=True,
                                coverage_path=study.output / "details/sample_coverage.csv")
            for seed in study.seeds(trial.model):
                run = load_run(checkpoint / f"seed_{seed}")
                # Rebuild sequences with the ORIGINAL fitted scalers and assert identical fit statistics.
                for s in ("input_scaler", "target_scaler"):
                    np.testing.assert_array_equal(run["data"][s].mean_, data[s].mean_)
                    np.testing.assert_array_equal(run["data"][s].scale_, data[s].scale_)
                run["data"] = data
                row, prediction = record_predictions(run, "test", trial.id)
                study.scores.append(row)
                study.predictions.append(prediction)
                rows.append(row)
            summaries.append({**trial_info(trial), "split": "test", "status": "ok", "reason": "", **aggregate_runs(rows)})
        except (UnavailableData, ValueError, FloatingPointError) as error:
            summaries.append({**trial_info(trial), "split": "test", "status": "unavailable", "reason": str(error), "MAE_mean": np.nan})
    if file_hash(selection_path) != frozen_hash:
        raise AssertionError("Test evaluation altered selection")
    return summaries


def save_observations(study, selected, summary, predictions):
    """보고서 대신 선택된 설정과 계산된 숫자만 짧게 저장합니다."""
    lines = ["# 실험 관찰값", "", f"MODE: {study.settings.mode}", ""]
    if study.settings.mode != "report":
        lines += ["동작 검사 결과 — 제출용 성능 아님", ""]
    for asset in SOURCES:
        winner = selected[(selected.asset == asset) & selected.selected_final].iloc[0]
        test_scores = summary[(summary.experiment_id == winner.experiment_id) & (summary.split == "test")]
        test_mae = test_scores.MAE_mean.iloc[0] if len(test_scores) else np.nan
        test_value = f"{test_mae:.6g}" if np.isfinite(test_mae) else "미산출"
        related_assets = json.loads(winner.related)
        lines += [f"## {asset}", "",
                  f"- Best model: {winner.model}", f"- Best features: {winner.features}",
                  f"- Best related assets: {', '.join(related_assets) or '없음 (R0)'}",
                  f"- Best lookback: {winner.lookback} observations",
                  f"- Best history: {winner.history_years} years",
                  f"- Validation MAE: {winner.MAE_mean:.6g}", f"- Test MAE: {test_value}", "",
                  "Feature experiment (선택 모델의 동일 조건 비교)"]
        for row in study.stage_rows:
            if row["asset"] == asset and row["model"] == winner.model and row["stage"] == "feature" and row.get("incremental_from"):
                change = row.get("incremental_improvement_pct", np.nan)
                if np.isfinite(change):
                    label = "개선" if change > 0 else "악화" if change < 0 else "변화 없음"
                    lines.append(f"- {row['incremental_from']} → {row['condition']}: MAE {abs(change):.3f}% {label}")
                else:
                    lines.append(f"- {row['incremental_from']} → {row['condition']}: 비교 불가 ({row['status']})")
        lines.append("")
    (study.output / "observations.md").write_text("\n".join(lines), encoding="utf-8")


def run_pilot(files, settings, output_folder, config_path=None):
    """대표 조건만 짧게 실행해 파일과 그래프가 만들어지는지 확인합니다."""
    if settings.mode != "pilot":
        raise ValueError("run_pilot requires MODE='pilot'")
    return run_experiment(files, settings, output_folder, config_path)


def run_report(files, settings, output_folder, config_path=None):
    """전체 비교 실험을 실행합니다. 보고서 문장은 자동 작성하지 않습니다."""
    if settings.mode != "report":
        raise ValueError("run_report requires MODE='report'")
    return run_experiment(files, settings, output_folder, config_path)


def run_experiment(files, settings, output_folder, config_path=None):
    """모든 비교 단계를 실행합니다. 선택표 저장을 마친 뒤에만 Test를 엽니다."""
    settings.validate()
    if settings.mode == "forecast_only":
        raise ValueError("Use run_forecast(report_folder, files, settings, output_folder) with a frozen report")
    config = load_config(config_path or Path(__file__).with_name("config.json"))
    if not isinstance(files, dict):
        files = find_csv(files, config)
    prices_by_asset, related_data, audit = load_data(files, settings.cutoff, config)
    for asset, frame in prices_by_asset.items():
        if frame.index[-1] != pd.Timestamp(settings.cutoff):
            raise UnavailableData(f"{asset}: requires confirmed {settings.cutoff} row")
        if asset == "BTC" and not frame.index.equals(pd.date_range(frame.index[0], settings.cutoff)):
            raise UnavailableData("BTC contains missing calendar-day rows")
    output = Path(output_folder)
    output.mkdir(parents=True, exist_ok=True)
    if any(output.iterdir()):
        raise ValueError("Use a new empty result directory")
    (output / "details").mkdir()
    save_data_check(prices_by_asset, related_data, audit, output)
    write_json(output / "details" / "config.json", config)
    manifest = {"schema_version": SCHEMA_VERSION, "mode": settings.mode, "config": asdict(settings), "status": "running",
                "selection_metric": "mean validation MAE, all seeds; ties retain incumbent", "representative_seed": 42,
                "target": "log(next_close/current_close)", "target_dates": "2026-10-14",
                "study_type": "sequential_greedy_not_global_grid", "python": platform.python_version(),
                "packages": {n: importlib.metadata.version(n) for n in ["numpy", "pandas", "scikit-learn", "torch", "matplotlib", "pandas_market_calendars"]},
                "registry_sha256": file_hash(output / "details" / "config.json"),
                "code_sha256": {n: code_hash(Path(__file__).with_name(n)) for n in ["experiment.py", "data.py", "plots.py"]},
                "stage5": "validation-only refinement enabled" if settings.refine_nn else "not requested",
                "availability_policy": config["note"]}
    write_json(output / "manifest.json", manifest)
    (output / "details" / "code").mkdir()
    for name in manifest["code_sha256"]:
        shutil.copy2(Path(__file__).with_name(name), output / "details" / "code" / name)
    correlations = train_correlations(prices_by_asset, related_data, config, settings)
    correlations.to_csv(output / "details/train_correlations.csv", index=False, encoding="utf-8-sig")
    study = Study(prices_by_asset, related_data, settings, config, output)
    try:
        selected_rows, controlled_ids = [], []
        for asset in SOURCES:
            for model in MODELS:
                chosen, controlled = study.choose_model(asset, model)
                controlled_ids.append(controlled)
                row = study.cache[chosen.id].copy()
                row["representative_seed"] = 0 if model == "LinearRegression" else 42
                row["checkpoint"] = (Path("runs") / chosen.id / f"seed_{row['representative_seed']}").as_posix()
                row["selection_mode"] = settings.mode
                row["best_epochs_json"] = json.dumps({str(seed): json.loads((output / "runs" / chosen.id / f"seed_{seed}" / "metadata.json").read_text())["best_epoch"]
                                                     for seed in study.seeds(model)})
                selected_rows.append(row)
        selected = pd.DataFrame(selected_rows)
        selected["selected_final"] = False
        for _, group in selected.groupby("asset", sort=False):
            winner = choose_best(group.to_dict("records"))
            selected.loc[selected.experiment_id == winner["experiment_id"], "selected_final"] = True
        selection_path = output / "selected_models.csv"
        selected.to_csv(selection_path, index=False, encoding="utf-8-sig")
        # Seal selection AND all checkpoint files before evaluating Test.
        manifest["selection_sha256"] = file_hash(selection_path)
        manifest["checkpoint_sha256"] = {p.relative_to(output).as_posix(): file_hash(p) for p in (output / "runs").glob("*/*/*") if p.is_file()}
        write_json(output / "manifest.json", manifest)
        test_summaries = evaluate_test(study, selected, controlled_ids, selection_path)
        summary = pd.DataFrame([{**r, "split": "validation"} for r in study.cache.values()] + test_summaries)
        predictions = pd.concat(study.predictions, ignore_index=True)
        summary.to_csv(output / "model_scores.csv", index=False, encoding="utf-8-sig")
        predictions.to_csv(output / "details/all_run_predictions.csv", index=False, encoding="utf-8-sig")
        test_predictions = predictions[(predictions.split == "test") & predictions.experiment_id.isin(selected.experiment_id)]
        test_predictions.to_csv(output / "test_predictions.csv", index=False, encoding="utf-8-sig")
        summary[summary.experiment_id.isin(controlled_ids)].to_csv(output / "details/controlled_models.csv", index=False, encoding="utf-8-sig")
        summary[summary.experiment_id.isin(selected.experiment_id)].to_csv(output / "details/best_per_model.csv", index=False, encoding="utf-8-sig")
        naive = []
        for (asset, split), p in predictions.groupby(["asset", "split"]):
            p = p.drop_duplicates("date")
            naive.append({"asset": asset, "split": split, **evaluate(p.actual, p.naive, p.naive)})
        pd.DataFrame(naive).to_csv(output / "details/naive_scores.csv", index=False, encoding="utf-8-sig")
        future = placeholder_forecasts(selected, settings, output, "needs_forecast_only" if settings.mode == "report" else "not_for_submission")
        study.flush()
        from plots import plot_results
        plot_results(study, selected, summary, predictions, correlations)
        save_observations(study, selected, summary, predictions)
        manifest.update(status="completed", actual_fits=study.fit_count, unique_configurations=len(study.cache),
                        report_note="Forecast prices remain blank until confirmed latest data are supplied.",
                        score_files_sha256={name: file_hash(output / name) for name in ["details/scores_each_run.csv", "model_scores.csv", "test_predictions.csv"]})
        write_json(output / "manifest.json", manifest)
        return {"output": output, "selection": selected, "summary": summary, "future": future}
    except Exception as error:
        manifest.update(status="failed", failure=f"{type(error).__name__}: {error}")
        write_json(output / "manifest.json", manifest)
        raise


def config_from_dict(params):
    params = params.copy()
    for key in ("lookbacks", "history_years", "seeds"):
        params[key] = tuple(params[key])
    return Config(**params)


def check_report(report_folder, allow_test=False):
    report = Path(report_folder).resolve()
    manifest = json.loads((report / "manifest.json").read_text(encoding="utf-8"))
    if manifest.get("status") != "completed" or manifest.get("schema_version") != SCHEMA_VERSION:
        raise ValueError("A completed current-schema report is required")
    allowed = {"report", "test"} if allow_test else {"report"}
    if manifest["mode"] not in allowed:
        raise ValueError("Pilot selection cannot be used for final forecasts")
    selection_path = report / "selected_models.csv"
    if file_hash(selection_path) != manifest["selection_sha256"]:
        raise ValueError("Frozen selection was modified")
    for relative, expected in manifest["checkpoint_sha256"].items():
        path = (report / relative).resolve()
        if report not in path.parents or file_hash(path) != expected:
            raise ValueError("Model checkpoint was changed or has an unsafe path")
    for name, expected in manifest["score_files_sha256"].items():
        if file_hash(report / name) != expected:
            raise ValueError("Original evaluation scores changed")
    if file_hash(report / "details" / "config.json") != manifest["registry_sha256"]:
        raise ValueError("Frozen candidate/availability registry changed")
    legacy = manifest["code_sha256"] in (COMPATIBLE_REPORT_CODE, COMPATIBLE_REPLAY_CODE)
    for name, expected in manifest["code_sha256"].items():
        if name not in COMPATIBLE_REPORT_CODE:
            raise ValueError("Unexpected report code file")
        if code_hash(report / "details" / "code" / name) != expected:
            raise ValueError("Report code snapshot changed")
        if not legacy and code_hash(Path(__file__).with_name(name)) != expected:
            raise ValueError("Report implementation differs from current code; use its original code for forecast_only")
    selection = pd.read_csv(selection_path)
    if len(selection) != 12 or selection[["asset", "model"]].duplicated().any():
        raise ValueError("Expected exactly 3 assets x 4 selected model configurations")
    if set(selection.asset) != set(SOURCES) or any(set(g.model) != set(MODELS) for _, g in selection.groupby("asset")):
        raise ValueError("Incorrect selected assets/models")
    if any(int(g.selected_final.sum()) != 1 for _, g in selection.groupby("asset")):
        raise ValueError("Each asset needs exactly one final selected model")
    for row in selection.itertuples():
        trial = load_trial(row.configuration_json)
        if trial.id != row.experiment_id or trial.asset != row.asset or trial.model != row.model:
            raise ValueError("Selected configuration identity mismatch")
        if row.n_runs != (1 if row.model == "LinearRegression" else 3) and manifest["mode"] == "report":
            raise ValueError("Incomplete report seeds")
    return manifest, selection


def forecast_trial(trial, frame, related_data, settings, config, output, as_of, report=None, epochs=None):
    # Input dates and historical joins define the data boundary, not the execution clock.
    frame = frame.loc[frame.index < pd.Timestamp(settings.target_date)].copy()
    if frame.empty or len(future_dates(trial.asset, frame.index[-1], settings.target_date)) != 1:
        raise UnavailableData("One-step requires 2026-10-13 data")
    related = {}
    for name in trial.related:
        if name not in related_data:
            raise UnavailableData(f"Missing related CSV: {name}")
        source = related_data[name]
        related[name] = source.loc[source.index < pd.Timestamp(settings.target_date)].copy()
    features, merge_audit = make_inputs(frame, trial, related, config)
    window = features.iloc[-trial.lookback:]
    if len(window) != trial.lookback or not np.isfinite(window.to_numpy()).all():
        raise UnavailableData("Latest input coverage incomplete; no imputation")
    used = merge_audit[merge_audit.date.isin(window.index)] if len(merge_audit) else merge_audit
    if len(used) and (pd.to_datetime(used.available_utc, utc=True) >
                      pd.to_datetime(used.decision_utc, utc=True)).any():
        raise RuntimeError("Future related input")
    related_dates = {name: str(pd.Timestamp(g.source_date.max()).date()) for name, g in used.groupby("candidate")} if len(used) else {}
    if len(used):
        used.to_csv(output/"details"/f"merge_audit_{trial.id}.csv", index=False)
    seeds = (0,) if trial.model == "LinearRegression" else (42, 123, 2026)
    data = None
    if settings.forecast_refit:
        data = prepare_data(frame, trial, settings, related, config, refit_end=frame.index[-1],
                            coverage_path=output/"details/sample_coverage.csv")
    elif report is None:
        raise UnavailableData("Robust forecast requires REFIT=True")
    values, fitted_epochs = {}, {}
    for seed in seeds:
        if report is not None:
            run = load_run(Path(report)/"runs"/trial.id/f"seed_{seed}")
            if run["trial"] != trial:
                raise ValueError("Checkpoint differs from frozen selection")
            epoch = int(run["best_epoch"])
        else:
            epoch = int(epochs[str(seed)])
        if settings.forecast_refit:
            if trial.model != "LinearRegression" and not 1 <= epoch <= trial.epochs:
                raise ValueError("Invalid fixed refit epoch")
            training = replace(settings, **{k: getattr(trial, k) for k in
                ("hidden_size", "num_layers", "learning_rate", "batch_size", "epochs", "patience", "gradient_clip")})
            fit = train_model(trial.model, data, seed, training, refit_epochs=epoch if seed else None)
            run = {**fit, "trial": trial, "name": trial.model, "seed": seed, "data": data}
            save_run(run, output/"runs"/trial.id/f"seed_{seed}")
        if list(window) != run["data"]["columns"]:
            raise ValueError("Forecast feature schema changed")
        X = run["data"]["input_scaler"].transform(window)[None].astype(np.float32)
        values[seed] = float(predict_close(run, X, [frame.close.iloc[-1]])[0])
        fitted_epochs[str(seed)] = int(run["best_epoch"])
    if not np.isfinite(list(values.values())).all() or min(values.values()) <= 0:
        raise UnavailableData("Nonfinite/nonpositive forecast")
    mean, std = float(np.mean(list(values.values()))), float(np.std(list(values.values())))
    last = float(frame.close.iloc[-1])
    pct = (mean/last-1)*100
    volatility = float(frame.close.pct_change(fill_method=None).iloc[-20:].std()*100)
    return {"predicted_close": mean, "seed_prediction_mean": mean, "seed_prediction_std": std,
            **{f"seed_prediction_{s}": values.get(s, np.nan) for s in (42, 123, 2026)},
            "official_seed42_close": values.get(42, np.nan), "seed_count": len(values),
            "seed_mean": mean, "seed_std": std, "last_close": last, "naive_close": last,
            "naive_prediction": last, "predicted_return_pct": pct, "distance_from_naive_pct": abs(pct),
            "recent_return_std_pct": volatility, "warning": "large_predicted_return" if abs(pct) > 4*volatility else "",
            "latest_confirmed_date": str(frame.index[-1].date()), "last_confirmed_target_date": str(frame.index[-1].date()),
            "last_confirmed_related_dates": json.dumps(related_dates, sort_keys=True), "horizon": 1,
            "refit_epochs": fitted_epochs[str(seeds[0])], "seed_refit_epochs": json.dumps(fitted_epochs)}


def run_forecast(report_folder, files, settings, output_folder, robustness_folder=None):
    """Load frozen choices. Optionally refit identical configs; never score/select on old Test."""
    settings.validate()
    if settings.mode not in {"forecast_only", "test"}:
        raise ValueError("Use MODE='forecast_only'")
    report = Path(report_folder).resolve()
    source_manifest, selected = check_report(report, allow_test=settings.mode == "test")
    saved_settings = config_from_dict(source_manifest["config"])
    config = load_config(report / "details" / "config.json")
    if not isinstance(files, dict):
        files = find_csv(files, config)
    # Reject every target-day row even if it contains apparently complete OHLCV.
    max_date = pd.Timestamp(saved_settings.target_date) - pd.Timedelta(days=1)
    prices_by_asset, related_data, audit = load_data(files, max_date, config)
    as_of = pd.Timestamp(settings.as_of_utc) if settings.as_of_utc else pd.Timestamp.now(tz="UTC")
    if as_of.tzinfo is None:
        raise ValueError("as_of_utc must include a UTC offset")
    as_of = as_of.tz_convert("UTC")
    before = report_files(report)
    output = new_analysis_output(output_folder, report)
    save_data_check(prices_by_asset, related_data, audit, output)
    manifest = {"schema_version": SCHEMA_VERSION, "mode": settings.mode, "status": "running", "as_of_utc": str(as_of),
                "source_report": str(report), "selection_sha256": source_manifest["selection_sha256"],
                "forecast_refit": settings.forecast_refit, "representative_seed": 42,
                "refit_policy": "same frozen config; each seed's report-best epoch; mean of 42/123/2026 prices; no selection",
                "availability_policy": config["note"], "predicted_date": saved_settings.target_date,
                "execution_time_policy": "record only; inputs end before target date; historical availability joins unchanged"}
    write_json(output / "manifest.json", manifest)
    records = []
    for row in selected.itertuples():
        trial = load_trial(row.configuration_json)
        record = {"asset": row.asset, "model": row.model, "experiment_id": row.experiment_id,
                  "configuration_json": row.configuration_json, "date": saved_settings.target_date,
                  "selected_final": row.selected_final, "seed": row.representative_seed,
                  "predicted_close": np.nan, "status": "unavailable", "reason": "",
                  "refit": settings.forecast_refit, "as_of_utc": str(as_of)}
        record.update({key: np.nan for key in ["last_close", "predicted_return_pct", "naive_close",
                      "distance_from_naive_pct", "seed_mean", "seed_std", "seed_prediction_mean", "seed_prediction_std",
                      "seed_prediction_42", "seed_prediction_123", "seed_prediction_2026"]})
        record.update(last_confirmed_target_date="", last_confirmed_related_dates="{}", warning="")
        try:
            forecast_settings = replace(saved_settings, device=settings.device, forecast_refit=settings.forecast_refit)
            record.update(forecast_trial(trial, prices_by_asset[row.asset], related_data, forecast_settings,
                                         config, output, as_of, report=report), status="ok", reason="")
        except (UnavailableData, ValueError, FloatingPointError) as error:
            record["reason"] = str(error)
        records.append(record)
    future = pd.DataFrame(records)
    future.to_csv(output / "all_predictions_1014.csv", index=False, encoding="utf-8-sig")
    final = future[future.selected_final]
    final.to_csv(output / "final_predictions_1014.csv", index=False, encoding="utf-8-sig")
    diagnostics = future.copy()
    for asset, group in future.groupby("asset"):
        values = group.loc[group.status == "ok", "predicted_close"]
        for name, value in {"mean": values.mean(), "median": values.median(), "min": values.min(),
                            "max": values.max(), "std": values.std(ddof=0)}.items():
            diagnostics.loc[diagnostics.asset == asset, f"model_consensus_{name}"] = value
    diagnostics.to_csv(output/"forecast_diagnostics_1014.csv", index=False)
    future.to_csv(output/"seed_forecast_compare.csv", index=False)
    # Detect accidental rewriting of evaluation artifacts and selection.
    check_report(report, allow_test=settings.mode == "test")
    manifest["status"] = "completed" if (future.status == "ok").all() else "incomplete_missing_or_invalid_data"
    manifest["successful_candidates"] = int((future.status == "ok").sum())
    manifest["ready_final_values"] = int((final.status == "ok").sum())
    write_json(output / "manifest.json", manifest)
    notes = ["# 최종 예측 수치", "", f"상태: {manifest['status']}", f"실행 기록 시각: {as_of}",
             f"Refit: {settings.forecast_refit}", "",
             "|종목|모델|예측 종가(USD)|상태|", "|---|---|---:|---|"]
    for r in final.itertuples():
        value = f"{r.predicted_close:.2f}" if r.status == "ok" else "미산출"
        notes.append(f"|{r.asset}|{r.model}|{value}|{r.status}: {r.reason}|")
    (output / "observations.md").write_text("\n".join(notes), encoding="utf-8")
    shutil.copytree(report / "figures", output / "figures")
    robust = robust_forecast(robustness_folder, report, source_manifest, prices_by_asset, related_data,
                             settings, output, as_of) if robustness_folder else pd.DataFrame(
                                 [{"asset": a, "predicted_close": np.nan, "status": "not_requested", "reason": "No robustness analysis supplied"} for a in SOURCES])
    robust.to_csv(output/"robust_predictions_1014.csv", index=False)
    comparison = final[["asset", "model", "predicted_close", "status"]].rename(columns={"predicted_close": "OFFICIAL FORECAST"})
    comparison = comparison.merge(robust[["asset", "predicted_close", "reason"]].rename(columns={"predicted_close": "ROBUST FORECAST"}), on="asset")
    comparison.to_csv(output/"forecast_comparison_1014.csv", index=False)
    print(comparison.to_string(index=False))
    if before != report_files(report):
        raise RuntimeError("Official Report changed")
    return {"output": output, "future": future, "selection": selected, "robust": robust}


def report_files(report):
    return {p.relative_to(report).as_posix(): file_hash(p) for p in Path(report).rglob("*") if p.is_file()}


def new_analysis_output(output, report):
    output, report = Path(output).resolve(), Path(report).resolve()
    if output == report or report in output.parents or output in report.parents:
        raise ValueError("Use an output folder separate from the official Report")
    output.mkdir(parents=True, exist_ok=True)
    if any(output.iterdir()):
        raise ValueError("Use a new empty result directory")
    (output / "details").mkdir()
    return output


def robust_score(predictions, folds, options):
    assert_pretest(predictions.date)
    records = []
    for fold in folds:
        p = predictions[predictions.fold == fold["fold"]]
        if p.date.duplicated().any():
            raise RuntimeError("Duplicate validation targets")
        if len(p) and (p.date.min() < pd.Timestamp(fold["validation_start"]) or p.date.max() > pd.Timestamp(fold["validation_end"])):
            raise RuntimeError("Prediction outside its validation fold")
        count, total = len(p), fold["total_samples"]
        coverage = count / total if total else 0
        valid = count >= options["minimum_fold_samples"] and coverage >= options["minimum_fold_coverage"]
        row = {**fold, "usable_samples": count, "validation_coverage": coverage,
               "selection_eligible": valid, "status": "ok" if count else "unavailable",
               "selection_reason": "" if valid else "insufficient_validation_coverage"}
        if count:
            metrics = evaluate(p.actual, p.predicted, p.previous)
            naive = float(np.abs(p.actual-p.previous).mean())
            improvement = 100*(naive-metrics["MAE"])/naive if naive else np.nan
            row.update(metrics)
            row.update(naive_MAE=naive, improvement_vs_naive_pct=improvement,
                       mae_vs_naive_pct=-improvement, beats_naive=metrics["MAE"] < naive,
                       mean_abs_predicted_return_pct=float(np.abs(p.predicted/p.previous-1).mean()*100),
                       mean_abs_actual_return_pct=float(np.abs(p.actual/p.previous-1).mean()*100))
        records.append(row)
    each = pd.DataFrame(records)
    valid = each[each.selection_eligible]
    summary = {"selection_eligible": len(valid) == len(folds), "valid_fold_count": len(valid),
               "average_validation_coverage": float(each.validation_coverage.mean()),
               "selection_reason": "all_folds_pass" if len(valid) == len(folds) else "insufficient_fold_coverage",
               "fold_MAE_mean": np.nan, "fold_MAE_std": np.nan, "worst_fold_MAE": np.nan}
    if len(valid):
        summary.update(fold_MAE_mean=float(valid.MAE.mean()), fold_MAE_std=float(valid.MAE.std(ddof=0)),
                       fold_MAPE_mean=float(valid.MAPE_pct.mean()),
                       fold_direction_accuracy_mean=float(valid.direction_accuracy_pct.mean()),
                       worst_fold_MAE=float(valid.MAE.max()), naive_MAE=float(valid.naive_MAE.mean()),
                       mae_vs_naive_pct=float(100*(valid.MAE.mean()-valid.naive_MAE.mean())/valid.naive_MAE.mean()) if valid.naive_MAE.mean() else np.nan,
                       mean_improvement_vs_naive_pct=float(valid.improvement_vs_naive_pct.mean()),
                       median_improvement_vs_naive_pct=float(valid.improvement_vs_naive_pct.median()),
                       folds_beating_naive=int(valid.beats_naive.sum()))
    return summary, each


def rank_robust(records, options):
    eligible = [r for r in records if r.get("selection_eligible") is True and np.isfinite(r.get("fold_MAE_mean", np.nan))]
    if not eligible:
        raise UnavailableData("No condition passed all walk-forward folds")
    best = min(r["fold_MAE_mean"] for r in eligible)
    tied = [r for r in eligible if r["fold_MAE_mean"] <= best*(1+options["near_tie_relative"])]
    return min(tied, key=lambda r: (r["fold_MAE_std"], r["worst_fold_MAE"], -r["folds_beating_naive"], r["fold_MAE_mean"]))


def calibrate_predictions(predictions, alpha):
    assert_pretest(predictions.date)
    if alpha not in (.25, .5, .75, 1.):
        raise ValueError("Unsupported alpha")
    result = predictions.copy()
    if alpha != 1.:
        result["predicted"] = result.previous * np.exp(alpha*np.log(result.predicted/result.previous))
    return result


def combine_predictions(tables, model_weight=1.):
    if model_weight not in (1., .75, .5):
        raise ValueError("Unsupported equal/naive mixture")
    for table in tables:
        assert_pretest(table.date)
    common = None
    for table in tables:
        p = table.set_index(["fold", "date"])[["actual", "previous", "predicted"]]
        if p.index.duplicated().any():
            raise RuntimeError("Duplicate ensemble targets")
        if common is None:
            common = p.copy()
        else:
            a, b = common.align(p, join="inner", axis=0)
            np.testing.assert_array_equal(a[["actual", "previous"]], b[["actual", "previous"]])
            common = a.copy()
            common["predicted"] += b.predicted
    common["predicted"] = model_weight*common.predicted/len(tables) + (1-model_weight)*common.previous
    return common.reset_index()


class RobustStudy:
    def __init__(self, prices, related, settings, config, output):
        self.prices, self.related, self.settings, self.config, self.output = prices, related, settings, config, output
        self.options = config["robustness"]
        self.folds = {a: walkforward_folds(f, self.options) for a, f in prices.items()}
        self.cache, self.predictions, self.trials, self.epochs = {}, {}, {}, {}
        self.each, self.seed_rows, self.stages = [], [], []
        self.fit_count, self.fit_seconds = 0, 0.

    def evaluate(self, trial):
        if trial.id in self.cache:
            return self.cache[trial.id]
        self.trials[trial.id] = trial
        predictions, errors, epochs, coverage_rows = [], {}, {}, []
        for fold in self.folds[trial.asset]:
            coverage = None
            try:
                data = prepare_fold(self.prices[trial.asset], trial, self.settings, self.related, self.config, fold)
                coverage = data["sample_coverage"].copy()
                coverage.insert(0, "fold", fold["fold"])
                coverage.to_csv(self.output/"details"/f"coverage_{trial.id}_fold{fold['fold']}.csv", index=False)
                mask = data["masks"]["validation"]
                actual, previous = data["actual"][mask], data["previous"][mask]
                seeds = (0,) if trial.model == "LinearRegression" else (42, 123, 2026)
                prices = []
                for seed in seeds:
                    training = replace(self.settings, **{k: getattr(trial, k) for k in
                        ("hidden_size", "num_layers", "learning_rate", "batch_size", "epochs", "patience", "gradient_clip")})
                    fit = train_model(trial.model, data, seed, training)
                    price = predict_close({**fit, "data": data}, data["X"][mask], previous)
                    if not np.isfinite(price).all() or (price <= 0).any():
                        raise UnavailableData("Nonfinite/nonpositive fold predictions")
                    prices.append(price)
                    epochs.setdefault(str(seed), []).append(int(fit["best_epoch"]))
                    self.fit_count += 1
                    self.fit_seconds += fit["fit_seconds"]
                    self.seed_rows.append({"asset": trial.asset, "model": trial.model, "experiment_id": trial.id,
                                           "fold": fold["fold"], "phase": "validation", "seed": str(seed),
                                           **evaluate(actual, price, previous)})
                price = np.mean(prices, axis=0)
                self.seed_rows.append({"asset": trial.asset, "model": trial.model, "experiment_id": trial.id,
                                       "fold": fold["fold"], "phase": "validation", "seed": "mean",
                                       **evaluate(actual, price, previous)})
                predictions.append(pd.DataFrame({"fold": fold["fold"], "date": data["dates"][mask],
                                                 "actual": actual, "previous": previous, "predicted": price}))
            except (UnavailableData, ValueError, FloatingPointError) as error:
                errors[fold["fold"]] = str(error)
                coverage = getattr(error, "sample_coverage", coverage)
            counts = {"fold": fold["fold"]}
            if coverage is not None:
                by_split = coverage.set_index("split")
                for split in ("train", "validation"):
                    for key in ("total_samples", "usable_samples", "dropped_samples"):
                        counts[f"dataset_{split}_{key}"] = int(by_split.loc[split, key])
            coverage_rows.append(counts)
        prediction = pd.concat(predictions, ignore_index=True) if predictions else pd.DataFrame(columns=["fold", "date", "actual", "previous", "predicted"])
        summary, each = robust_score(prediction, self.folds[trial.asset], self.options)
        each = each.merge(pd.DataFrame(coverage_rows), on="fold", how="left")
        each["reason"] = each.fold.map(errors).fillna("")
        for key, value in {"asset": trial.asset, "model": trial.model, "experiment_id": trial.id}.items():
            each[key] = value
        self.each.append(each)
        result = {**trial_info(trial), **summary}
        self.cache[trial.id], self.predictions[trial.id], self.epochs[trial.id] = result, prediction, epochs
        budget = 75*self.options["n_folds"]*3
        remaining = (budget-self.fit_count)*self.fit_seconds/max(1, self.fit_count)
        write_json(self.output/"details/progress.json", {"actual_fits": self.fit_count, "fit_budget_upper_bound": budget,
                   "estimated_remaining_seconds_upper": max(0, remaining), "completed_conditions": len(self.cache)})
        print(f"{trial.asset} {trial.model} {trial.features} R{len(trial.related)} W{trial.lookback} {trial.history_years}y | folds {summary['valid_fold_count']}/{len(each)} | MAE {summary['fold_MAE_mean']:.4g} | fits {self.fit_count} | remaining upper ~{max(0, remaining)/60:.1f} min", flush=True)
        self.flush()
        return result

    def stage(self, name, trials):
        records = [self.evaluate(t) for t in trials]
        chosen = rank_robust(records, self.options)
        self.stages.extend({**r, "stage": name, "selected_in_stage": r["experiment_id"] == chosen["experiment_id"]} for r in records)
        return self.trials[chosen["experiment_id"]]

    def search_nvda(self, model):
        t = Trial("NVDA", model, history_years=3, hidden_size=self.settings.hidden_size,
                  num_layers=self.settings.num_layers, learning_rate=self.settings.learning_rate,
                  batch_size=self.settings.batch_size, epochs=self.settings.epochs, patience=self.settings.patience,
                  gradient_clip=self.settings.gradient_clip)
        t = self.stage("feature", [replace(t, features=f) for f in FEATURE_SETS])
        singles = [replace(t, related=(a,)) for a in self.config["candidates"]["NVDA"] if a in self.related]
        records = [self.evaluate(s) for s in singles]
        ranked = sorted([r for r in records if r["selection_eligible"]], key=lambda r: r["fold_MAE_mean"])
        self.stages.extend({**r, "stage": "related_single", "selected_in_stage": False} for r in records)
        names = [self.trials[r["experiment_id"]].related[0] for r in ranked]
        candidates = [t] + [self.trials[r["experiment_id"]] for r in ranked]
        candidates += [replace(t, related=tuple(names[:n])) for n in (3, 5) if len(names) >= n]
        t = self.stage("related", candidates)
        t = self.stage("lookback", [replace(t, lookback=n) for n in self.options["lookbacks"]])
        return self.stage("history", [replace(t, history_years=n) for n in self.options["history_years"]])

    def flush(self):
        pd.DataFrame(self.cache.values()).to_csv(self.output/"walkforward_scores.csv", index=False)
        if self.each:
            each = pd.concat(self.each, ignore_index=True)
            each.to_csv(self.output/"walkforward_each_fold.csv", index=False)
            each.to_csv(self.output/"naive_comparison.csv", index=False)
        pd.DataFrame(self.seed_rows).to_csv(self.output/"seed_forecast_compare.csv", index=False)
        pd.DataFrame(self.stages).to_csv(self.output/"details/stages.csv", index=False)


def robust_recommendation(study, asset, trials):
    calibrated, calibration_rows, tables = [], [], {}
    for trial in trials:
        raw = study.evaluate(trial)
        raw_table = study.predictions[trial.id]
        variants = []
        for alpha in study.options["alphas"]:
            table = calibrate_predictions(raw_table, alpha)
            summary, _ = robust_score(table, study.folds[asset], study.options)
            row = {"asset": asset, "model": trial.model, "experiment_id": trial.id, "alpha": alpha, **summary}
            row["raw_MAE"] = raw["fold_MAE_mean"]
            row["MAE_improvement"] = raw["fold_MAE_mean"]-row["fold_MAE_mean"]
            variants.append(row)
            tables[(trial.id, alpha)] = table
        valid = [v for v in variants if v["selection_eligible"] and (v["alpha"] == 1 or v["fold_MAE_mean"] < raw["fold_MAE_mean"])]
        if valid:
            best = rank_robust(valid, study.options)
            calibrated.append(best)
        else:
            best = None
        calibration_rows.extend({**v, "selected_alpha": best is not None and v["alpha"] == best["alpha"]} for v in variants)
    ordered = []
    while calibrated:
        best = rank_robust(calibrated, study.options)
        ordered.append(best)
        calibrated.remove(best)
    if not ordered:
        raise UnavailableData(f"{asset}: no robust candidate")
    candidates = []
    for name, members, weight in [("single", ordered[:1], 1.), ("top2", ordered[:2], 1.),
                                  ("top3", ordered[:3], 1.), ("model75_naive25", ordered[:1], .75),
                                  ("model50_naive50", ordered[:1], .5)]:
        if name in {"top2", "top3"} and len(members) < int(name[-1]):
            continue
        table = combine_predictions([tables[(r["experiment_id"], r["alpha"])] for r in members], weight)
        summary, _ = robust_score(table, study.folds[asset], study.options)
        specification = []
        for r in members:
            trial = study.trials[r["experiment_id"]]
            specification.append({"trial": asdict(trial), "alpha": r["alpha"],
                                  "epochs": {s: max(1, int(np.median(v))) for s, v in study.epochs[trial.id].items()}})
        candidates.append({"asset": asset, "ensemble_type": name, "model_weight": weight,
                           "components_json": json.dumps(specification, sort_keys=True), **summary})
    best = rank_robust(candidates, study.options)
    for row in candidates:
        row["selected"] = row["ensemble_type"] == best["ensemble_type"]
    return best, calibration_rows, candidates


def run_robustness(report_folder, files, settings, output_folder, config_path=None):
    settings.validate()
    if settings.mode not in {"robustness", "test"}:
        raise ValueError("Use MODE='robustness'")
    report = Path(report_folder).resolve()
    source, selected = check_report(report, allow_test=settings.mode == "test")
    before = report_files(report)
    config = load_config(report/"details/config.json")
    config["robustness"] = load_config(config_path)["robustness"]
    options = config["robustness"]
    if not options["enabled"]:
        raise ValueError("robustness is disabled in config.json")
    if not 0 < options["minimum_fold_coverage"] <= 1 or options["minimum_fold_samples"] < 1 or not 0 <= options["near_tie_relative"] <= .05:
        raise ValueError("Invalid robustness coverage/tie settings")
    if list(options["alphas"]) != [.25, .5, .75, 1.]:
        raise ValueError("Use alpha 0.25/0.50/0.75/1.00")
    files = find_csv(files, config) if not isinstance(files, dict) else files
    prices, related, audit = load_data(files, "2026-09-09", config)
    for frame in {**prices, **related}.values():
        assert_pretest(frame.index)
    output = new_analysis_output(output_folder, report)
    save_data_check(prices, related, audit, output)
    study = RobustStudy(prices, related, settings, config, output)
    started = time.perf_counter()
    manifest = {"mode": settings.mode, "kind": "robustness", "status": "running", "source_report": str(report),
                "source_selection_sha256": source["selection_sha256"], "options": options,
                "settings": asdict(settings), "config": config, "selection_end": "2026-09-09",
                "folds": study.folds, "fold_length_unit": "target trading observations",
                "required_valid_folds": options["n_folds"], "seed_policy": "mean of 42/123/2026 prices; linear once",
                "ranking": "MAE first; within 1% default: std, worst MAE, wins vs naive, MAE",
                "ensemble_space": "price; alpha scales log return of seed-mean price",
                "code_sha256": {n: code_hash(Path(__file__).with_name(n)) for n in COMPATIBLE_REPORT_CODE}}
    write_json(output/"manifest.json", manifest)
    try:
        recommendations, calibration, ensembles = [], [], []
        for asset in SOURCES:
            official = selected[(selected.asset == asset) & selected.selected_final].iloc[0]
            original = load_trial(official.configuration_json)
            original_result = study.evaluate(original)
            trials = []
            for model in MODELS:
                try:
                    trial = study.search_nvda(model) if asset == "NVDA" else replace(original, model=model)
                    study.evaluate(trial)
                    trials.append(trial)
                except UnavailableData:
                    continue
            if original.id not in [t.id for t in trials] and original_result["selection_eligible"]:
                # Existing NVDA choice remains a candidate, without reading its Test scores.
                same = next((t for t in trials if t.model == original.model), None)
                winner = rank_robust([study.evaluate(t) for t in [original] + ([same] if same else [])], options)
                trials = [t for t in trials if t.model != original.model] + [study.trials[winner["experiment_id"]]]
            best, c, e = robust_recommendation(study, asset, trials)
            calibration.extend(c)
            ensembles.extend(e)
            components = json.loads(best["components_json"])
            first = components[0]
            recommendations.append({"asset": asset, "original_model": original.model, "original_features": original.features,
                "original_related": json.dumps(original.related), "original_lookback": original.lookback,
                "original_history": original.history_years, "original_experiment_id": original.id,
                "robust_model": "+".join(c["trial"]["model"] for c in components),
                "robust_features": first["trial"]["features"], "robust_related": json.dumps(first["trial"]["related"]),
                "robust_lookback": first["trial"]["lookback"], "robust_history": first["trial"]["history_years"],
                "robust_alpha": first["alpha"], "ensemble_type": best["ensemble_type"],
                "components_json": best["components_json"], "model_weight": best["model_weight"],
                "walkforward_MAE": best["fold_MAE_mean"], "walkforward_MAE_std": best["fold_MAE_std"],
                "walkforward_MAPE": best["fold_MAPE_mean"], "folds_beating_naive": best["folds_beating_naive"],
                "naive_walkforward_MAE": best["naive_MAE"], "selection_reason": "pretest walk-forward MAE and tie-break",
                "selection_max_date": "2026-09-09"})
        study.flush()
        selection_path = output/"robust_selected_models.csv"
        pd.DataFrame(recommendations).to_csv(selection_path, index=False)
        pd.DataFrame(calibration).to_csv(output/"calibration_compare.csv", index=False)
        pd.DataFrame(ensembles).to_csv(output/"ensemble_compare.csv", index=False)
        predictions = pd.concat([p.assign(experiment_id=i, asset=study.trials[i].asset, model=study.trials[i].model)
                                 for i, p in study.predictions.items() if len(p)], ignore_index=True)
        assert_pretest(predictions.date)
        predictions.to_csv(output/"details/validation_predictions.csv", index=False)
        from plots import plot_robustness
        plot_robustness(output, recommendations)
        save_robustness_notes(study, recommendations, calibration, ensembles)
        manifest.update(status="completed", selection_sha256=file_hash(selection_path), actual_fits=study.fit_count,
                        elapsed_seconds=time.perf_counter()-started, fit_seconds=study.fit_seconds,
                        average_fit_seconds=study.fit_seconds/max(1, study.fit_count))
        write_json(output/"manifest.json", manifest)
    except Exception as error:
        manifest.update(status="failed", reason=str(error), actual_fits=study.fit_count)
        write_json(output/"manifest.json", manifest)
        raise
    finally:
        if before != report_files(report):
            raise RuntimeError("Official Report changed")
    return {"output": output, "selection": pd.DataFrame(recommendations), "manifest": manifest}


def save_robustness_notes(study, recommendations, calibration, ensembles):
    lines = ["# 안정성 분석 메모", "", "2026-09-09까지의 자료만 사용. Test 미사용.",
             f"모든 fold가 coverage 기준을 통과한 조건만 선택. MAE 차이 {study.options['near_tie_relative']*100:g}% 이내는 std·worst MAE·Naive 승수 순.", ""]
    for row in recommendations:
        asset = row["asset"]
        original = study.cache[row["original_experiment_id"]]
        original_folds = next(g for g in study.each if g.experiment_id.iloc[0] == row["original_experiment_id"])
        lines += [(f"{asset}: 기존 {row['original_model']} MAE={original['fold_MAE_mean']:.4f}, "
                  f"std={original['fold_MAE_std']:.4f}, 유효 fold={original['valid_fold_count']}, "
                  f"Naive 승수={original.get('folds_beating_naive', 0)}."),
                  (f"추천 {row['robust_model']} / {row['ensemble_type']}: MAE={row['walkforward_MAE']:.4f}, "
                  f"std={row['walkforward_MAE_std']:.4f}, Naive MAE={row['naive_walkforward_MAE']:.4f}.")]
        if row["original_model"] == "LinearRegression" and "mean_abs_predicted_return_pct" in original_folds:
            lines.append(f"기존 LinearRegression 평균 |예측수익률|={original_folds.mean_abs_predicted_return_pct.mean():.3f}%, "
                         f"|실제수익률|={original_folds.mean_abs_actual_return_pct.mean():.3f}%.")
        candidates = [v for v in calibration if v["asset"] == asset and v["alpha"] == 1 and v["selection_eligible"]]
        if candidates:
            candidates.sort(key=lambda v: v["fold_MAE_mean"])
            lines.append("모델별 MAE: " + ", ".join(f"{v['model']} {v['fold_MAE_mean']:.4f}" for v in candidates) + ".")
            if len(candidates) > 1:
                lines.append(f"1·2위 MAE 차이={candidates[1]['fold_MAE_mean']-candidates[0]['fold_MAE_mean']:.4f}.")
        for c in calibration:
            if c["asset"] == asset and c["selected_alpha"]:
                raw = study.predictions[c["experiment_id"]]
                _, a = robust_score(raw, study.folds[asset], study.options)
                _, b = robust_score(calibrate_predictions(raw, c["alpha"]), study.folds[asset], study.options)
                improved = int((b.get("MAE", pd.Series(dtype=float)) < a.get("MAE", pd.Series(dtype=float))).sum())
                lines.append(f"{c['model']} alpha={c['alpha']}: raw MAE={c['raw_MAE']:.4f}, "
                             f"조정 MAE={c['fold_MAE_mean']:.4f}, 개선 fold={improved}.")
                if c["model"] == "LinearRegression" and "mean_abs_predicted_return_pct" in a:
                    lines.append(f"LinearRegression 평균 |예측수익률|={a.mean_abs_predicted_return_pct.mean():.3f}%, "
                                 f"|실제수익률|={a.mean_abs_actual_return_pct.mean():.3f}%. 과대 여부는 이 수치로 비교.")
        for e in ensembles:
            if e["asset"] == asset:
                lines.append(f"{e['ensemble_type']}: MAE={e['fold_MAE_mean']:.4f}, std={e['fold_MAE_std']:.4f}, "
                             f"선택={e['selected']}.")
        lines.append("")
    (study.output/"observations_robustness.md").write_text("\n".join(lines), encoding="utf-8")


def robust_forecast(folder, report, source_manifest, prices, related, settings, output, as_of):
    folder = Path(folder).resolve()
    if folder == output or folder in output.parents or output in folder.parents:
        raise ValueError("Forecast output must be separate from robustness analysis")
    manifest = json.loads((folder/"manifest.json").read_text(encoding="utf-8"))
    if manifest.get("kind") != "robustness" or manifest.get("status") != "completed":
        raise ValueError("Completed robustness analysis required")
    if settings.mode != "test" and manifest["mode"] == "test":
        raise ValueError("Synthetic robustness cannot produce production forecasts")
    if manifest["source_selection_sha256"] != source_manifest["selection_sha256"]:
        raise ValueError("Robustness belongs to a different Report")
    path = folder/"robust_selected_models.csv"
    if file_hash(path) != manifest["selection_sha256"]:
        raise ValueError("Robust selection changed")
    compatible = manifest["code_sha256"] == COMPATIBLE_REPLAY_CODE
    for name, value in manifest["code_sha256"].items():
        if name not in COMPATIBLE_REPORT_CODE or (not compatible and code_hash(Path(__file__).with_name(name)) != value):
            raise ValueError("Robustness code version changed")
    assert_pretest([manifest["selection_end"]])
    selected = pd.read_csv(path)
    assert_pretest(pd.to_datetime(selected.selection_max_date))
    if len(selected) != 3 or set(selected.asset) != set(SOURCES):
        raise ValueError("Expected three robust selections")
    forecast_settings = replace(config_from_dict(manifest["settings"]), device=settings.device,
                                forecast_refit=settings.forecast_refit)
    sub = output/"robustness"
    (sub/"details").mkdir(parents=True)
    records, cache = [], {}
    for row in selected.itertuples():
        record = {"asset": row.asset, "model": row.robust_model, "ensemble_type": row.ensemble_type,
                  "predicted_close": np.nan, "status": "unavailable", "reason": ""}
        try:
            adjusted = []
            details = []
            for component in json.loads(row.components_json):
                trial = load_trial(json.dumps(component["trial"]))
                if trial.asset != row.asset:
                    raise ValueError("Robust component asset mismatch")
                if trial.id not in cache:
                    cache[trial.id] = forecast_trial(trial, prices[row.asset], related, forecast_settings,
                                                     manifest["config"], sub, as_of, epochs=component["epochs"])
                result = cache[trial.id]
                alpha = component["alpha"]
                if alpha not in (.25, .5, .75, 1.):
                    raise ValueError("Invalid frozen alpha")
                adjusted.append(result["last_close"]*np.exp(alpha*np.log(result["predicted_close"]/result["last_close"])))
                details.append({"asset": row.asset, "model": trial.model, "alpha": alpha, **result})
            if row.model_weight not in (1., .75, .5):
                raise ValueError("Invalid frozen mixture")
            last = details[0]["last_close"]
            predicted = float(row.model_weight*np.mean(adjusted)+(1-row.model_weight)*last)
            reason = f"walk-forward 선택: {row.robust_model}, {row.ensemble_type}; alpha=" + ",".join(str(d["alpha"]) for d in details)
            record.update(predicted_close=predicted, last_close=last, predicted_return_pct=100*(predicted/last-1),
                          status="ok", reason=reason, component_predictions_json=json.dumps(details),
                          last_confirmed_target_date=details[0]["last_confirmed_target_date"])
        except (UnavailableData, ValueError, FloatingPointError) as error:
            record["reason"] = str(error)
        records.append(record)
    pd.DataFrame([{"experiment_id": key, **value} for key, value in cache.items()]).to_csv(sub/"seed_forecast_compare.csv", index=False)
    return pd.DataFrame(records)


def main():
    import argparse
    parser = argparse.ArgumentParser(description="Investing.com staged RNN assignment")
    parser.add_argument("--mode", choices=["pilot", "report", "robustness", "forecast_only"], default="pilot")
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--out", dest="output_folder", type=Path, required=True)
    parser.add_argument("--report-dir", dest="report_folder", type=Path)
    parser.add_argument("--robustness-dir", type=Path)
    parser.add_argument("--config", type=Path, default=Path(__file__).with_name("config.json"))
    parser.add_argument("--no-refit", action="store_true")
    parser.add_argument("--refine-nn", action="store_true")
    parser.add_argument("--device", default=None)
    args = parser.parse_args()
    settings = load_settings(args.config, mode=args.mode, refit=not args.no_refit)
    settings = replace(settings, refine_nn=settings.refine_nn or args.refine_nn,
                       device=args.device or settings.device)
    if args.mode in {"forecast_only", "robustness"}:
        if args.report_folder is None:
            parser.error("robustness/forecast_only requires --report-dir")
        if args.mode == "robustness":
            run_robustness(args.report_folder, args.data, settings, args.output_folder, args.config)
        else:
            run_forecast(args.report_folder, args.data, settings, args.output_folder, args.robustness_dir)
    else:
        runner = run_pilot if args.mode == "pilot" else run_report
        runner(args.data, settings, args.output_folder, args.config)


if __name__ == "__main__":
    main()
