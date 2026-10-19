"""CSV 읽기 → 특징 계산 → 날짜 분리 → Train 기준 정규화."""
import hashlib
import json
import re
from dataclasses import asdict, dataclass
from pathlib import Path

import numpy as np
import pandas as pd
from sklearn.preprocessing import StandardScaler

FEATURE_SETS = ("F0_CLOSE", "F1_OHLC", "F2_OHLCV", "F3_TECHNICAL")
MODELS = ("SimpleRNN", "LSTM", "GRU", "LinearRegression")
SOURCES = {
    "NVDA": "https://www.investing.com/equities/nvidia-corp-historical-data",
    "GOLD": "https://www.investing.com/commodities/gold-historical-data",
    "BTC": "https://www.investing.com/crypto/bitcoin/historical-data",
}


class UnavailableData(ValueError):
    """A requested condition lacks data; do not substitute another condition."""


@dataclass(frozen=True)
class Config:
    mode: str = "pilot"
    train_end: str = "2026-07-09"
    validation_start: str = "2026-07-10"
    test_start: str = "2026-09-10"
    cutoff: str = "2026-10-09"
    target_date: str = "2026-10-14"
    lookbacks: tuple = (20, 60, 120)
    history_years: tuple = (1, 3, 5)
    seeds: tuple = (42, 123, 2026)
    base_lookback: int = 20
    base_history_years: int = 1
    hidden_size: int = 32
    num_layers: int = 1
    learning_rate: float = .001
    batch_size: int = 32
    epochs: int = 60
    patience: int = 8
    gradient_clip: float = 1.0
    min_train_samples: int = 100
    minimum_validation_samples: int = 20
    minimum_validation_coverage: float = .70
    device: str = "auto"
    refine_nn: bool = False
    forecast_refit: bool = True
    as_of_utc: str | None = None

    def validate(self):
        if self.mode not in {"pilot", "report", "robustness", "forecast_only", "test"}:
            raise ValueError("MODE must be pilot/report/robustness/forecast_only")
        fixed = (self.train_end, self.validation_start, self.test_start, self.cutoff, self.target_date)
        if fixed != ("2026-07-09", "2026-07-10", "2026-09-10", "2026-10-09", "2026-10-14"):
            raise ValueError("The assignment evaluation/target dates must remain fixed")
        if self.mode in {"report", "forecast_only"} and self.seeds != (42, 123, 2026):
            raise ValueError("Report uses exactly seeds 42, 123, 2026; no seed search")
        if self.mode == "report" and (self.lookbacks != (20, 60, 120) or self.history_years != (1, 3, 5)):
            raise ValueError("Report must compare 20/60/120 observations and 1/3/5 years")
        if min(self.lookbacks) < 2 or min(self.history_years) < 1:
            raise ValueError("Invalid lookback/history")
        if self.base_lookback not in self.lookbacks or self.base_history_years not in self.history_years:
            raise ValueError("Base condition must be part of the specified comparisons")
        if min(self.epochs, self.patience, self.hidden_size, self.num_layers, self.batch_size) < 1:
            raise ValueError("Training parameters must be positive")
        if self.minimum_validation_samples < 1 or not 0 < self.minimum_validation_coverage <= 1:
            raise ValueError("Invalid validation selection coverage thresholds")


@dataclass(frozen=True)
class Trial:
    asset: str
    model: str
    features: str = "F0_CLOSE"
    related: tuple = ()
    lookback: int = 20
    history_years: int = 1
    hidden_size: int = 32
    num_layers: int = 1
    learning_rate: float = .001
    batch_size: int = 32
    epochs: int = 60
    patience: int = 8
    gradient_clip: float = 1.0

    @property
    def id(self):
        digest = hashlib.sha256(json.dumps(asdict(self), sort_keys=True).encode()).hexdigest()[:14]
        return f"{self.asset}_{self.model}_{digest}"


def load_config(path=None):
    """config.json을 읽고 필수 종목과 기존 정보 시점 규칙을 확인합니다."""
    path = path or Path(__file__).with_name("config.json")
    config = json.loads(Path(path).read_text(encoding="utf-8"))
    if config["targets"] != list(SOURCES) or config["models"] != list(MODELS):
        raise ValueError("The assignment requires the original 3 targets and 4 models")
    if set(config["candidates"]) != set(SOURCES):
        raise ValueError("Registry needs NVDA/GOLD/BTC candidates")
    for names in config["candidates"].values():
        if len(names) != 5 or len(set(names)) != 5:
            raise ValueError("Each candidate registry must contain five distinct symbols")
    if config["external_availability_delay_days"] < 2 or config["primary_decision_offset_hours"] < 36:
        raise ValueError("Date-only availability defaults must remain conservative")
    return config


def load_settings(path=None, mode="pilot", refit=True):
    """초보자는 MODE만 바꾸고 나머지 실행 설정은 config.json에서 읽습니다."""
    config = load_config(path)
    settings = Config(mode=mode, forecast_refit=refit, **config["dates"], **config["training"],
                      seeds=tuple(config["seeds"]), lookbacks=tuple(config["lookbacks"]),
                      history_years=tuple(config["history_years"]))
    settings.validate()
    return settings


def parse_number(value):
    if pd.isna(value):
        return np.nan
    text = str(value).strip().replace(",", "").replace("\u2212", "-")
    if text in {"", "-", "--", "N/A", "n/a", "null"}:
        return np.nan
    match = re.fullmatch(r"([+-]?(?:\d+(?:\.\d*)?|\.\d+))(?:([KMBTkmbt])|(%))?", text)
    if not match:
        raise ValueError(f"Invalid Investing numeric value: {value!r}")
    scale = {"": 1, "K": 1e3, "M": 1e6, "B": 1e9, "T": 1e12}
    return float(match[1]) * scale[(match[2] or "").upper()]


def ohlc_warnings(frame):
    """Open/Close의 범위 이탈을 찾습니다. 가격을 보정하거나 행을 제거하지 않습니다."""
    values = frame.reindex(columns=["open", "high", "low", "close"])
    open_outside = (values.open < values.low) | (values.open > values.high)
    close_outside = (values.close < values.low) | (values.close > values.high)
    flagged = values.assign(open_outside_range=open_outside, close_outside_range=close_outside)
    flagged = flagged.loc[open_outside | close_outside].copy()
    flagged.index.name = "date"
    flagged["severity"] = "warning"
    return flagged.reset_index()


def load_csv(path, cutoff=None):
    """Read raw CSV without modifying it. Rows after cutoff are excluded BEFORE price parsing."""
    path = Path(path)
    try:
        raw = pd.read_csv(path, encoding="utf-8-sig", dtype=str)
    except UnicodeDecodeError:
        raw = pd.read_csv(path, encoding="cp949", dtype=str)
    raw.columns = raw.columns.str.strip()
    aliases = {"date": ("Date", "날짜"), "close": ("Price", "Close", "종가"),
               "open": ("Open", "시가"), "high": ("High", "고가"), "low": ("Low", "저가"),
               "volume": ("Vol.", "Volume", "거래량"), "change_pct": ("Change %", "변동 %"),
               "available_at": ("AvailableAt", "available_at", "확정시각")}
    cols = {name: next((v for v in options if v in raw), None) for name, options in aliases.items()}
    if cols["date"] is None or cols["close"] is None:
        raise ValueError(f"{path.name}: Date/날짜 and Price/종가 columns are required")
    text = raw[cols["date"]].str.strip().str.replace(
        r"(\d{4})\s*\.\s*(\d{1,2})\s*\.\s*(\d{1,2})\.?", r"\1-\2-\3", regex=True)
    dates = pd.to_datetime(text, format="mixed", dayfirst=False, errors="raise")
    if dates.isna().any() or (dates != dates.dt.normalize()).any():
        raise ValueError("Daily dates required")
    if dates.duplicated().any():
        raise ValueError(f"{path.name}: duplicate dates; inspect the source")
    was_sorted = dates.is_monotonic_increasing
    keep = np.ones(len(raw), dtype=bool) if cutoff is None else dates <= pd.Timestamp(cutoff)
    excluded = int((~keep).sum())
    raw, dates = raw.loc[keep].copy(), dates.loc[keep]
    result = pd.DataFrame(index=pd.DatetimeIndex(dates.to_numpy(), name="date"))
    for name in ("close", "open", "high", "low", "volume", "change_pct"):
        if cols[name] is not None:
            result[name] = raw[cols[name]].map(parse_number).to_numpy()
    if result.empty or not np.isfinite(result.close).all() or (result.close <= 0).any():
        raise ValueError(f"{path.name}: close prices must be finite and positive")
    for name in ("open", "high", "low"):
        if name in result and ((result[name].dropna() <= 0).any() or np.isinf(result[name]).any()):
            raise ValueError(f"{path.name}: invalid {name} values")
    if "volume" in result and ((result.volume.dropna() < 0).any() or np.isinf(result.volume).any()):
        raise ValueError(f"{path.name}: negative/nonfinite volume")
    if {"high", "low"} <= set(result) and (result.high < result.low).any():
        raise ValueError(f"{path.name}: High < Low; invalid price range")
    if cols["available_at"] is not None:
        availability = raw[cols["available_at"]]
        if availability.isna().any() or not availability.str.contains(r"(?:Z|[+-]\d\d:\d\d)$").all():
            raise ValueError("available_at needs explicit UTC offsets on every row")
        result["available_at"] = pd.to_datetime(availability, format="mixed", utc=True).to_numpy()
        if (pd.DatetimeIndex(result.available_at) < result.index.tz_localize("UTC")).any():
            raise ValueError("A bar cannot be available before its labelled date")
    result = result.sort_index()
    warnings = ohlc_warnings(result)
    audit = {"file": path.name, "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
             "rows": len(result), "row_count": len(result), "first_date": str(result.index[0].date()), "last_date": str(result.index[-1].date()),
             "input_was_ascending": bool(was_sorted), "excluded_after_cutoff": excluded,
             "columns": ",".join(result.columns), "missing_volume_rows": int(result.volume.isna().sum()) if "volume" in result else len(result),
             "max_gap_days": float(result.index.to_series().diff().dt.days.max()),
             "largest_abs_return_pct": float(result.close.pct_change().abs().max() * 100),
             "ohlc_warning_count": len(warnings),
             "open_outside_range_count": int(warnings.open_outside_range.sum()),
             "close_outside_range_count": int(warnings.close_outside_range.sum())}
    return result, audit


def primary_availability(frame, config):
    if "available_at" in frame:
        return pd.DatetimeIndex(pd.to_datetime(frame.available_at, utc=True))
    return frame.index.tz_localize("UTC") + pd.Timedelta(hours=config["primary_decision_offset_hours"])


def make_features(frame, kind):
    if kind not in FEATURE_SETS:
        raise ValueError(f"Unknown feature set: {kind}")
    required = ["close"] if kind == "F0_CLOSE" else ["open", "high", "low", "close"]
    if kind in {"F2_OHLCV", "F3_TECHNICAL"}:
        required.append("volume")
    missing = set(required) - set(frame)
    if missing:
        raise UnavailableData(f"Missing columns: {sorted(missing)}")
    features = frame[required].copy()
    if kind == "F3_TECHNICAL":
        close, volume = frame.close, frame.volume
        returns = np.log(close).diff()
        features = features.assign(log_return=returns, ma5_ratio=close.rolling(5).mean()/close-1,
                     ma20_ratio=close.rolling(20).mean()/close-1, vol20=returns.rolling(20).std(),
                     high_low_ratio=(frame.high-frame.low)/close,
                     close_open_ratio=(close-frame.open)/frame.open, log_volume=np.log1p(volume),
                     volume_ma20_ratio=volume/volume.rolling(20).mean().replace(0, np.nan)-1)
    return features


def merge_related(frame, features, related, related_data, config):
    """Backward as-of by conservative/verified availability, never by same-day label."""
    decisions = primary_availability(frame, config)
    result, audit = features.copy(), []
    for name in related:
        if name not in related_data:
            raise UnavailableData(f"Missing related CSV: {name}.csv")
        related_prices = related_data[name]
        available = (pd.DatetimeIndex(pd.to_datetime(related_prices.available_at, utc=True)) if "available_at" in related_prices else
                     related_prices.index.tz_localize("UTC") + pd.Timedelta(days=config["external_availability_delay_days"]))
        right = pd.DataFrame({"available": available, "source_date": related_prices.index,
                              "value": np.log(related_prices.close).diff().to_numpy()}).sort_values("available")
        left = pd.DataFrame({"decision": decisions, "row": np.arange(len(frame))}).sort_values("decision")
        joined = pd.merge_asof(left, right, left_on="decision", right_on="available", direction="backward",
                               tolerance=pd.Timedelta(days=config["max_external_age_days"]))
        joined = joined.sort_values("row")
        if (joined.available.dropna() > joined.loc[joined.available.notna(), "decision"]).any():
            raise AssertionError("Future external observation leaked")
        result[f"ext_{name}_return"] = joined.value.to_numpy()
        audit.append(pd.DataFrame({"date": frame.index, "candidate": name,
                                  "decision_utc": joined.decision.to_numpy(),
                                  "available_utc": joined.available.to_numpy(), "source_date": joined.source_date.to_numpy()}))
    return result, pd.concat(audit, ignore_index=True) if audit else pd.DataFrame()


def history_start(years, train_end):
    return pd.Timestamp(train_end) - pd.DateOffset(years=int(years)) + pd.Timedelta(days=1)


def make_inputs(frame, trial, related_data, config):
    return merge_related(frame, make_features(frame, trial.features), trial.related, related_data, config)


def split_data(dates, start_date, train_end, settings, include_test=False, refit=False):
    """각 타깃 날짜가 Train/Validation/Test 중 어디에 속하는지 표시합니다."""
    train_mask = np.asarray((dates >= start_date) & (dates <= train_end))
    val_mask = np.asarray((dates >= pd.Timestamp(settings.validation_start)) & (dates < pd.Timestamp(settings.test_start))) if not refit else np.zeros(len(dates), dtype=bool)
    test_mask = np.asarray(dates >= pd.Timestamp(settings.test_start)) if not refit and include_test else np.zeros(len(dates), dtype=bool)
    return train_mask, val_mask, test_mask


def scale_data(features, scaler_rows, targets, train_mask):
    """Train 행에만 맞춘 정규화 기준으로 전체 입력과 타깃을 변환합니다."""
    input_scaler = StandardScaler().fit(features.loc[scaler_rows])
    # Missing rows stay missing. Only complete original rows can enter a window.
    finite_rows = np.isfinite(features.to_numpy(dtype=float)).all(axis=1)
    scaled_features = np.full(features.shape, np.nan)
    scaled_features[finite_rows] = input_scaler.transform(features.loc[finite_rows])
    target_scaler = StandardScaler().fit(targets[train_mask, None])
    scaled_targets = target_scaler.transform(targets[:, None]).ravel().astype(np.float32)
    return scaled_features, scaled_targets, input_scaler, target_scaler


def save_sample_coverage(coverage, path):
    """동일 조건의 재검사는 교체하고 selection/test/refit 기록은 나눠 저장합니다."""
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists():
        previous = pd.read_csv(path)
        coverage = pd.concat([previous, coverage], ignore_index=True)
    coverage = coverage.drop_duplicates(["experiment_id", "phase", "split"], keep="last")
    coverage.to_csv(path, index=False, encoding="utf-8-sig")


def prepare_data(frame, trial, settings, related_data, config, include_test=False, refit_end=None,
                 coverage_path=None):
    """과거 특징 생성 → 기간 검사 → 날짜 분리 → Train 정규화 → 입력 창 생성."""
    end = pd.Timestamp(refit_end) if refit_end is not None else pd.Timestamp(settings.cutoff if include_test else settings.test_start) - pd.Timedelta(days=0 if include_test else 1)
    frame = frame.loc[:end].copy()
    features, merge_audit = make_inputs(frame, trial, related_data, config)
    start_date = history_start(trial.history_years, refit_end or settings.train_end)
    if frame.index[0] > start_date + pd.Timedelta(days=7):
        raise UnavailableData(f"{trial.history_years}y history unavailable; requested targets from {start_date.date()}")
    first = frame.index.searchsorted(start_date)
    positions = np.arange(first, len(frame))
    dates = frame.index[positions]
    train_end = pd.Timestamp(refit_end or settings.train_end)
    train_mask, val_mask, test_mask = split_data(dates, start_date, train_end, settings, include_test, refit_end is not None)

    # Keep the full observation calendar. Never drop rows before slicing windows:
    # that would silently join nonconsecutive observations and change the target.
    external_columns = [c for c in features if c.startswith("ext_")]
    primary_columns = [c for c in features if c not in external_columns]
    def bad_windows(columns):
        bad_rows = ~np.isfinite(features[columns].to_numpy(dtype=float)).all(axis=1)
        cumulative = np.r_[0, np.cumsum(bad_rows)]
        return cumulative[positions] - cumulative[np.maximum(positions-trial.lookback, 0)] > 0

    missing_feature = bad_windows(primary_columns) | (positions < trial.lookback)
    external_missing = bad_windows(external_columns)
    usable = ~(missing_feature | external_missing)
    candidate_dates = dates.copy()
    candidate_masks = {"train": train_mask, "validation": val_mask, "test": test_mask}
    phase = "refit" if refit_end is not None else ("test" if include_test else "selection")
    coverage_rows, failures = [], []
    for split, mask in candidate_masks.items():
        requested = split == "train" or (refit_end is None and (split == "validation" or include_test))
        total, count = int(mask.sum()), int((mask & usable).sum())
        minimum = settings.min_train_samples if split == "train" else 1
        bad_columns = [c for c in primary_columns if any(
            not np.isfinite(features[c].iloc[max(0, i-trial.lookback):i].to_numpy()).all()
            for i in positions[mask & missing_feature])]
        causes = []
        if bad_columns:
            causes.append("missing/nonfinite " + ", ".join("Volume" if c == "volume" else c for c in bad_columns))
        if (mask & (positions < trial.lookback)).any():
            causes.append("insufficient input history / warm-up")
        if (mask & external_missing).any():
            causes.append("missing external coverage")
        status = "not_requested" if not requested else ("unavailable" if count < minimum else "ok")
        reason = ""
        if status == "unavailable":
            reason = f"{split.title()} usable samples = {count}; required >= {minimum}"
            reason += " due to " + ("; ".join(causes) or "insufficient dated observations")
            failures.append(reason)
        elif causes:
            reason = "Excluded affected windows: " + "; ".join(causes)
        coverage_rows.append({"asset": trial.asset, "model": trial.model, "experiment_id": trial.id,
                              "feature_set": trial.features, "related": ",".join(trial.related),
                              "lookback": trial.lookback, "history_years": trial.history_years,
                              "phase": phase, "split": split, "total_samples": total,
                              "usable_samples": count, "dropped_samples": total-count,
                              "dropped_missing_feature": int((mask & missing_feature).sum()),
                              "dropped_external_coverage": int((mask & external_missing).sum()),
                              "dropped_both": int((mask & missing_feature & external_missing).sum()),
                              "status": status, "reason": reason})
    coverage = pd.DataFrame(coverage_rows)
    if coverage_path is not None:
        save_sample_coverage(coverage, coverage_path)
    if failures:
        error = UnavailableData("; ".join(failures))
        error.sample_coverage = coverage
        raise error

    positions, dates = positions[usable], dates[usable]
    train_mask, val_mask, test_mask = (mask[usable] for mask in candidate_masks.values())
    # Data outside the selected history can supply context, never training targets or scaler fit.
    scaler_rows = ((frame.index >= start_date) & (frame.index <= train_end)
                   & np.isfinite(features.to_numpy(dtype=float)).all(axis=1))
    available = primary_availability(frame, config)
    decisions = dates.tz_localize("UTC") + pd.Timedelta(hours=12)
    if any(available[i-trial.lookback:i].max() > decision for i, decision in zip(positions, decisions)):
        raise UnavailableData("An input bar was not available at the historical prediction time")
    targets = np.log(frame.close).diff().iloc[positions].to_numpy()
    scaled_features, y, input_scaler, target_scaler = scale_data(features, scaler_rows, targets, train_mask)
    windows = np.stack([scaled_features[i-trial.lookback:i] for i in positions]).astype(np.float32)
    if not np.isfinite(windows).all() or not np.isfinite(y).all():
        raise UnavailableData("Nonfinite sequence/target")
    return {"X": windows, "y": y, "dates": dates, "masks": {"train": train_mask, "validation": val_mask, "test": test_mask},
            "input_scaler": input_scaler, "target_scaler": target_scaler, "actual": frame.close.iloc[positions].to_numpy(),
            "previous": frame.close.shift(1).iloc[positions].to_numpy(), "columns": list(features),
            "train_start": str(start_date.date()), "train_end": str(train_end.date()),
            "input_end_dates": frame.index[positions-1], "merge_audit": merge_audit,
            "sample_coverage": coverage, "candidate_dates": candidate_dates, "usable_mask": usable,
            "scaler_first_date": str(frame.index[scaler_rows][0].date()),
            "scaler_last_date": str(frame.index[scaler_rows][-1].date())}


def find_csv(directory, config):
    """하위 폴더도 찾아 원본 그대로 읽습니다. BITCOIN.csv는 BTC의 파일명 별칭입니다."""
    names = list(SOURCES) + [s for group in config["candidates"].values() for s in group]
    found = {}
    for path in sorted(Path(directory).rglob("*")):
        if not path.is_file() or path.suffix.lower() != ".csv":
            continue
        name = "BTC" if path.stem.upper() == "BITCOIN" else path.stem.upper()
        if name in names:
            if name in found:
                raise ValueError(f"Multiple CSVs for {name}: {found[name]} and {path}. Keep one input per asset.")
            found[name] = path
    return found


def load_data(files, cutoff, config):
    missing = [name for name in SOURCES if name not in files or not Path(files[name]).is_file()]
    if missing:
        raise FileNotFoundError(f"Required Investing.com CSVs missing: {missing}. No synthetic replacement is allowed.")
    prices_by_asset, related_data, audits = {}, {}, []
    for name in list(SOURCES) + sorted({s for group in config["candidates"].values() for s in group}):
        if name not in files or not Path(files[name]).is_file():
            audits.append({"asset": name, "status": "skipped_missing_data", "file": f"{name}.csv"})
            continue
        frame, audit = load_csv(files[name], cutoff)
        audits.append({"asset": name, "status": "ok", "declared_source": SOURCES.get(name, "User-provided Investing.com export; verify instrument"), **audit})
        (prices_by_asset if name in SOURCES else related_data)[name] = frame
    return prices_by_asset, related_data, pd.DataFrame(audits)


def save_data_check(prices_by_asset, related_data, audit, output):
    """모든 모드에서 데이터 점검표와 원래 값의 OHLC 경고 행을 저장합니다."""
    output = Path(output)
    (output / "details").mkdir(parents=True, exist_ok=True)
    audit.to_csv(output / "data_check.csv", index=False, encoding="utf-8-sig")
    rows = []
    for asset, frame in {**prices_by_asset, **related_data}.items():
        warnings = ohlc_warnings(frame)
        warnings.insert(0, "file", audit.loc[audit.asset == asset, "file"].iloc[0])
        warnings.insert(0, "asset", asset)
        rows.append(warnings)
    columns = ["asset", "file", "date", "open", "high", "low", "close",
               "open_outside_range", "close_outside_range", "severity"]
    warnings = pd.concat(rows, ignore_index=True) if rows else pd.DataFrame(columns=columns)
    warnings[columns].to_csv(output / "details" / "ohlc_warnings.csv", index=False, encoding="utf-8-sig")


def assert_pretest(dates, test_start="2026-09-10"):
    """안정성 분석의 입력·선택 날짜에 Test가 섞이면 중단합니다."""
    dates = pd.DatetimeIndex(dates)
    if len(dates) and dates.max() >= pd.Timestamp(test_start):
        raise RuntimeError("Test leakage: robustness dates must be before 2026-09-10")


def walkforward_folds(frame, options):
    assert_pretest(frame.index)
    count, length = int(options["n_folds"]), int(options["validation_days"])
    if count not in (3, 4, 5) or length < 1:
        raise ValueError("Use 3-5 chronological folds and positive validation_days")
    if len(frame) <= count * length:
        raise UnavailableData("Insufficient observations for walk-forward folds")
    folds = []
    for i in range(count):
        start = len(frame) - (count-i)*length
        dates = frame.index[start:start+length]
        assert_pretest(dates)
        folds.append({"fold": i+1, "train_end": str((dates[0]-pd.Timedelta(days=1)).date()),
                      "validation_start": str(dates[0].date()), "validation_end": str(dates[-1].date()),
                      "total_samples": len(dates)})
    return folds


def prepare_fold(frame, trial, settings, related_data, config, fold):
    assert_pretest(frame.index)
    for related in related_data.values():
        assert_pretest(related.index)
    assert_pretest([fold["train_end"], fold["validation_start"], fold["validation_end"]])
    if not pd.Timestamp(fold["train_end"]) < pd.Timestamp(fold["validation_start"]) <= pd.Timestamp(fold["validation_end"]):
        raise RuntimeError("Invalid chronological fold")
    end = pd.Timestamp(fold["validation_end"])
    local = replace_settings_for_fold(settings, fold)
    prepared = prepare_data(frame.loc[:end], trial, local,
                            {k: v.loc[:end] for k, v in related_data.items()}, config)
    assert_pretest(prepared["dates"])
    if pd.Timestamp(prepared["scaler_last_date"]) >= pd.Timestamp(fold["validation_start"]):
        raise RuntimeError("Scaler overlaps validation")
    return prepared


def replace_settings_for_fold(settings, fold):
    from dataclasses import replace
    return replace(settings, train_end=fold["train_end"], validation_start=fold["validation_start"],
                   test_start=str((pd.Timestamp(fold["validation_end"])+pd.Timedelta(days=1)).date()),
                   cutoff=fold["validation_end"])
