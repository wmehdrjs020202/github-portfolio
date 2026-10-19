"""Synthetic model tests and optional read-only real GOLD sequence checks; no submission scores."""
import contextlib
import hashlib
import io
import json
import tempfile
import unittest
from dataclasses import replace
from pathlib import Path
from unittest.mock import patch

import experiment as engine
import numpy as np
import pandas as pd
from threadpoolctl import threadpool_limits

from data import (
    FEATURE_SETS,
    MODELS,
    Config,
    Trial,
    UnavailableData,
    assert_pretest,
    find_csv,
    history_start,
    load_config,
    load_csv,
    load_settings,
    make_features,
    merge_related,
    ohlc_warnings,
    parse_number,
    prepare_data,
    prepare_fold,
    walkforward_folds,
)

ROOT = Path(__file__).resolve().parent
TEST_ROOT = ROOT.parent / "tmp" / "staged_tests"
TEST_ROOT.mkdir(parents=True, exist_ok=True)


def synthetic(dates=None):
    dates = pd.date_range("2020-10-01", "2026-10-14") if dates is None else dates
    rng = np.random.default_rng(111)
    close = 100 * np.exp(np.cumsum(rng.normal(.0001, .012, len(dates))))
    opening = close * np.exp(rng.normal(0, .003, len(dates)))
    return pd.DataFrame({"close": close, "open": opening,
                         "high": np.maximum(close, opening)*1.005,
                         "low": np.minimum(close, opening)*.995,
                         "volume": rng.integers(1000, 100000, len(dates)).astype(float)}, index=dates)


def save_csv(frame, path):
    data = frame.rename(columns={"close": "Price", "open": "Open", "high": "High",
                                 "low": "Low", "volume": "Vol."}).copy()
    data.insert(0, "Date", frame.index.strftime("%m/%d/%Y"))
    data.to_csv(path, index=False)


class IntegrityTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        import torch
        torch.set_num_threads(1)

    def setUp(self):
        self.settings = Config(mode="test", epochs=1, hidden_size=4, batch_size=256,
                          seeds=(42,), device="cpu")
        self.frame = synthetic()
        self.config = load_config(ROOT / "config.json")
        self.trial = Trial("NVDA", "LSTM", epochs=1, hidden_size=4, batch_size=256)

    def data(self, frame=None, trial=None, **kwargs):
        return prepare_data(self.frame if frame is None else frame, trial or self.trial,
                       self.settings, {}, self.config, **kwargs)

    def test_numeric_suffixes(self):
        for text, expected in [("1,234.56", 1234.56), ("12.3K", 12300), ("4.5M", 4500000), ("1.2B", 1200000000)]:
            self.assertAlmostEqual(parse_number(text), expected)
        self.assertTrue(np.isnan(parse_number("-")))
        with self.assertRaises(ValueError):
            parse_number("bad")

    def test_code_hash_portable_across_windows_and_colab_line_endings(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            windows, linux = Path(temp)/"windows.py", Path(temp)/"linux.py"
            windows.write_bytes(b"a = 1\r\nb = 2\r\n")
            linux.write_bytes(b"a = 1\nb = 2\n")
            self.assertEqual(engine.code_hash(windows), engine.code_hash(linux))
            linux.write_bytes(b"a = 9\nb = 2\n")
            self.assertNotEqual(engine.code_hash(windows), engine.code_hash(linux))

    def test_korean_parser_sorted_raw_unchanged(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            path = Path(temp)/"test.csv"
            path.write_text("날짜,종가,시가,고가,저가,거래량\n2026.10.13,101,100,102,99,12.3K\n2026.10.12,100,99,101,98,4.5M\n", encoding="utf-8-sig")
            before = path.read_bytes()
            frame, _ = load_csv(path)
            self.assertTrue(frame.index.is_monotonic_increasing)
            self.assertEqual(frame.volume.iloc[-1], 12300)
            self.assertEqual(before, path.read_bytes())

    def test_duplicate_dates_rejected(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            path = Path(temp)/"test.csv"
            path.write_text("Date,Price\n10/12/2026,100\n10/12/2026,101\n")
            with self.assertRaisesRegex(ValueError, "[Dd]uplicate"):
                load_csv(path)

    def test_incomplete_target_row_excluded_before_numeric_parse(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            path = Path(temp)/"test.csv"
            path.write_text("Date,Price\n10/14/2026,UNFINISHED\n10/13/2026,100\n")
            frame, _ = load_csv(path, "2026-10-13")
            self.assertEqual(list(frame.close), [100])

    def test_missing_volume_not_invented(self):
        frame = self.frame.drop(columns="volume")
        self.assertEqual(make_features(frame, "F1_OHLC").shape[1], 4)
        with self.assertRaises(UnavailableData):
            make_features(frame, "F2_OHLCV")

    def test_original_ohlc_ranges_warn_without_modifying_values(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            path = Path(temp)/"GOLD.csv"
            path.write_text("Date,Price,Open,High,Low,Vol.\n"
                            "09/23/2026,4338.3,4390.5,4402.0,4347.0,12K\n"
                            "06/19/2026,4201.8,4275.9,4229.1,4190.9,14K\n"
                            "06/18/2026,105,95,102,98,10K\n"
                            "06/17/2026,102,98,102,98,10K\n")
            original = path.read_bytes()
            frame, audit = load_csv(path)
            self.assertEqual(path.read_bytes(), original)
            self.assertEqual(audit["ohlc_warning_count"], 3)
            self.assertEqual(audit["open_outside_range_count"], 2)
            self.assertEqual(audit["close_outside_range_count"], 2)
            warnings = ohlc_warnings(frame)
            self.assertEqual(len(warnings), 3)  # One row with both flags counts once.
            self.assertTrue((warnings.severity == "warning").all())
            for kind in ("F1_OHLC", "F2_OHLCV", "F3_TECHNICAL"):
                features = make_features(frame, kind)
                pd.testing.assert_frame_equal(features[["open", "high", "low", "close"]], frame[["open", "high", "low", "close"]])
            self.assertEqual(frame.loc["2026-09-23", "close"], 4338.3)
            self.assertEqual(frame.loc["2026-06-19", "open"], 4275.9)

    def test_high_less_than_low_still_fails_without_open_column(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            path = Path(temp)/"GOLD.csv"
            path.write_text("Date,Price,High,Low\n09/23/2026,100,99,101\n")
            with self.assertRaisesRegex(ValueError, "High < Low"):
                load_csv(path)

    def test_ohlc_warning_counts_respect_cutoff_and_missing_open(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            path = Path(temp)/"GOLD.csv"
            path.write_text("Date,Price,High,Low\n10/14/2026,999,110,90\n10/13/2026,120,110,90\n10/12/2026,100,110,90\n")
            frame, audit = load_csv(path, "2026-10-13")
            self.assertEqual(audit["ohlc_warning_count"], 1)
            self.assertEqual(audit["open_outside_range_count"], 0)
            self.assertEqual(audit["close_outside_range_count"], 1)
            self.assertEqual(list(ohlc_warnings(frame).date), [pd.Timestamp("2026-10-13")])

    def test_features_dimensions_and_causality(self):
        for kind, n in zip(FEATURE_SETS, (1, 4, 5, 13)):
            full = make_features(self.frame, kind)
            self.assertEqual(full.shape[1], n)
            pd.testing.assert_frame_equal(full.iloc[:100], make_features(self.frame.iloc[:100], kind))

    def test_scalers_and_train_do_not_see_future_shock(self):
        altered = self.frame.copy()
        altered.loc["2026-07-10":, "close"] *= 10
        a, b = self.data(), self.data(altered)
        np.testing.assert_array_equal(a["X"][a["masks"]["train"]], b["X"][b["masks"]["train"]])
        np.testing.assert_array_equal(a["y"][a["masks"]["train"]], b["y"][b["masks"]["train"]])
        np.testing.assert_array_equal(a["input_scaler"].mean_, b["input_scaler"].mean_)
        np.testing.assert_array_equal(a["target_scaler"].mean_, b["target_scaler"].mean_)
        self.assertEqual(a["scaler_last_date"], "2026-07-09")

    def test_target_is_next_row_not_an_input(self):
        a = self.data(include_test=True)
        self.assertTrue((a["input_end_dates"] < a["dates"]).all())
        altered = self.frame.copy()
        altered.loc["2026-09-15", "close"] *= 2
        b = self.data(altered, include_test=True)
        i = a["dates"].get_loc("2026-09-15")
        np.testing.assert_array_equal(a["X"][i], b["X"][i])
        self.assertNotEqual(a["y"][i], b["y"][i])

    def test_selection_data_has_no_test_targets(self):
        prepared_data = self.data()
        self.assertFalse(prepared_data["masks"]["test"].any())
        self.assertLess(prepared_data["dates"].max(), pd.Timestamp("2026-09-10"))

    def test_all_features_and_windows_share_target_dates(self):
        expected = self.data()["dates"]
        for kind in FEATURE_SETS:
            for w in (20, 60, 120):
                actual = self.data(trial=replace(self.trial, features=kind, lookback=w))["dates"]
                pd.testing.assert_index_equal(expected, actual)

    def test_histories_restrict_training_targets(self):
        val_dates = None
        for years in (1, 3, 5):
            prepared_data = self.data(trial=replace(self.trial, history_years=years))
            dates = prepared_data["dates"][prepared_data["masks"]["train"]]
            self.assertGreaterEqual(dates.min(), history_start(years, self.settings.train_end))
            self.assertEqual(dates.max(), pd.Timestamp("2026-07-09"))
            v = prepared_data["dates"][prepared_data["masks"]["validation"]]
            if val_dates is not None:
                pd.testing.assert_index_equal(v, val_dates)
            val_dates = v

    def test_short_history_unavailable_not_relabelled(self):
        with self.assertRaisesRegex(UnavailableData, "5y"):
            self.data(self.frame.loc["2024":], replace(self.trial, history_years=5))

    def test_external_join_respects_availability(self):
        x, audit = merge_related(self.frame, make_features(self.frame, "F0_CLOSE"), ("AMD",), {"AMD": self.frame}, self.config)
        valid = audit.dropna()
        self.assertTrue((valid.available_utc <= valid.decision_utc).all())
        self.assertTrue((valid.source_date < valid.date).all())
        shock = self.frame.copy()
        shock.loc["2026-09-01":, "close"] *= 9
        y, _ = merge_related(self.frame, make_features(self.frame, "F0_CLOSE"), ("AMD",), {"AMD": shock}, self.config)
        pd.testing.assert_frame_equal(x.loc[:"2026-08-31"], y.loc[:"2026-08-31"])

    def test_missing_and_stale_external_rejected(self):
        trial = replace(self.trial, related=("AMD",))
        with self.assertRaises(UnavailableData):
            self.data(trial=trial)
        with self.assertRaises(UnavailableData):
            prepare_data(self.frame, trial, self.settings, {"AMD": self.frame.loc[:"2025"]}, self.config)

    def test_technical_and_real_external_inputs_train(self):
        trial = replace(self.trial, features="F3_TECHNICAL", related=("AMD", "TSM"))
        prepared_data = prepare_data(self.frame, trial, self.settings, {"AMD": self.frame, "TSM": self.frame * 1.1}, self.config)
        self.assertEqual(prepared_data["X"].shape[2], 15)
        fitted = engine.train_model("LSTM", prepared_data, 42, self.settings)
        run = {**fitted, "data": prepared_data}
        self.assertTrue(np.isfinite(engine.predict_close(run, prepared_data["X"][-5:], prepared_data["previous"][-5:])).all())

    def test_verified_availability_and_late_bar_guard(self):
        frame = self.frame.copy()
        frame["available_at"] = frame.index.tz_localize("UTC") + pd.Timedelta(hours=25)
        self.data(frame)
        frame.loc["2026-08-01", "available_at"] += pd.Timedelta(days=2)
        with self.assertRaisesRegex(UnavailableData, "not available"):
            self.data(frame)

    def test_feature_incremental_effects_compare_adjacent_sets(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            study = engine.Study({"NVDA": self.frame}, {}, self.settings, self.config, Path(temp))
            values = dict(zip(FEATURE_SETS, (10., 8., 9., 7.)))
            def evaluate(trial):
                study.trials[trial.id] = trial
                return {**engine.trial_info(trial), "status": "ok", "MAE_mean": values[trial.features],
                        **engine.validation_eligibility(43, 43, self.settings)}
            trials = [(f, replace(self.trial, features=f), None) for f in FEATURE_SETS]
            with patch.object(study, "evaluate", side_effect=evaluate):
                _, rows = study.stage("feature", trials, self.trial.id)
            self.assertEqual(rows[2]["incremental_from"], "F1_OHLC")
            self.assertEqual(rows[2]["incremental_MAE_delta"], 1.)
            self.assertEqual(rows[2]["MAE_delta"], -1.)

    def test_selection_only_validation_and_complete_groups(self):
        records = [{"status": "ok", "selection_eligible": True, "MAE_mean": 2, "test_MAE": 100, "id": "validation_best"},
                   {"status": "ok", "selection_eligible": True, "MAE_mean": 3, "test_MAE": 0, "id": "test_best"},
                   {"status": "failed", "MAE_mean": .1, "id": "partial_seeds"}]
        self.assertEqual(engine.choose_best(records)["id"], "validation_best")

    def test_report_requires_three_seeds(self):
        with self.assertRaises(ValueError):
            replace(self.settings, mode="report").validate()

    def test_four_real_models_reproducible_and_reloadable(self):
        prepared_data = self.data()
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp, threadpool_limits(limits=1):
            for name in MODELS:
                seed = 0 if name == "LinearRegression" else 42
                trial = replace(self.trial, model=name)
                run = {**engine.train_model(name, prepared_data, seed, self.settings), "name": name, "seed": seed, "trial": trial, "data": prepared_data}
                again = {**engine.train_model(name, prepared_data, seed, self.settings), "data": prepared_data}
                x, prev = prepared_data["X"][-5:], prepared_data["previous"][-5:]
                expected = engine.predict_close(run, x, prev)
                np.testing.assert_allclose(expected, engine.predict_close(again, x, prev))
                engine.save_run(run, Path(temp)/name)
                np.testing.assert_allclose(expected, engine.predict_close(engine.load_run(Path(temp)/name), x, prev))

    def test_refit_has_no_validation_and_uses_fixed_epochs(self):
        prepared_data = self.data(refit_end=pd.Timestamp("2026-10-13"))
        self.assertEqual(prepared_data["train_start"], "2025-10-14")
        self.assertFalse(prepared_data["masks"]["validation"].any())
        self.assertFalse(prepared_data["masks"]["test"].any())
        fit = engine.train_model("LSTM", prepared_data, 42, self.settings, refit_epochs=2)
        self.assertEqual(fit["best_epoch"], 2)
        self.assertTrue(all(np.isnan(r["validation_loss"]) for r in fit["history"]))

    def test_metrics_relative_to_naive(self):
        actual, prev = np.array([11., 9.]), np.array([10., 10.])
        self.assertEqual(engine.evaluate(actual, actual, prev)["improvement_vs_naive_pct"], 100)
        self.assertEqual(engine.evaluate(actual, prev, prev)["improvement_vs_naive_pct"], 0)

    def test_test_requires_saved_selection(self):
        with self.assertRaisesRegex(RuntimeError, "Persist selected_models"):
            engine.evaluate_test(None, None, None, TEST_ROOT/"NONEXISTENT_SELECTION.csv")

    def test_calendar_horizons(self):
        self.assertEqual(len(engine.future_dates("NVDA", "2026-10-09", "2026-10-14")), 3)
        self.assertEqual(len(engine.future_dates("BTC", "2026-10-09", "2026-10-14")), 5)
        self.assertEqual(len(engine.future_dates("GOLD", "2026-10-13", "2026-10-14")), 1)

    def test_staged_ranking_uses_single_validation_scores(self):
        ranks = {"TSM": 1., "AMD": 2., "QCOM": 3., "AVGO": 4., "INTC": 5.}
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            study = engine.Study({"NVDA": self.frame}, {k: self.frame for k in ranks},
                                 replace(self.settings, seeds=(42, 123, 2026)), self.config, Path(temp))
            def evaluate(trial):
                score = ranks[trial.related[0]] if len(trial.related) == 1 else (.5 if len(trial.related) == 3 else 8.)
                row = {**engine.trial_info(trial), "status": "ok", "MAE_mean": score, "test_MAE": -score,
                       **engine.validation_eligibility(43, 43, self.settings)}
                study.trials[trial.id] = trial
                study.cache[trial.id] = row
                return row.copy()
            with patch.object(study, "evaluate", side_effect=evaluate):
                chosen, _ = study.choose_model("NVDA", "LSTM")
            self.assertEqual(chosen.related, ("TSM", "AMD", "QCOM"))
            self.assertLess(len(study.cache), 25)
            self.assertEqual(next(r for r in study.stage_rows if r["condition"] == "R5")["status"], "ok")


class SimpleInterfaceTests(unittest.TestCase):
    def test_json_defaults_equal_previous_experiment_settings(self):
        self.assertEqual(load_settings(ROOT/"config.json", mode="report"), Config(mode="report"))

    def test_training_settings_are_actually_loaded_from_json(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            config = load_config(ROOT/"config.json")
            config["training"]["hidden_size"] = 16
            path = Path(temp)/"config.json"
            path.write_text(json.dumps(config), encoding="utf-8")
            settings = load_settings(path)
            self.assertEqual(settings.hidden_size, 16)
            config["dates"]["train_end"] = "2026-07-10"
            path.write_text(json.dumps(config), encoding="utf-8")
            with self.assertRaises(ValueError):
                load_settings(path)

    def test_nested_csv_and_bitcoin_alias_without_raw_changes(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            folder = Path(temp)
            (folder/"related").mkdir()
            for name in ("NVDA.csv", "GOLD.csv", "BITCOIN.csv", "related/AMD.csv"):
                (folder/name).write_bytes(b"Date,Price\n10/09/2026,100\n")
            before = {str(p): p.read_bytes() for p in folder.rglob("*.csv")}
            found = find_csv(folder, load_config(ROOT/"config.json"))
            self.assertEqual(set(found), {"NVDA", "GOLD", "BTC", "AMD"})
            self.assertEqual(found["BTC"].name, "BITCOIN.csv")
            self.assertEqual(before, {str(p): p.read_bytes() for p in folder.rglob("*.csv")})
            (folder/"BTC.csv").write_bytes(b"Date,Price\n10/09/2026,101\n")
            with self.assertRaisesRegex(ValueError, "Multiple CSVs"):
                find_csv(folder, load_config(ROOT/"config.json"))

    def test_mode_entry_points_use_the_same_experiment(self):
        for mode, runner in (("pilot", engine.run_pilot), ("report", engine.run_report)):
            settings = load_settings(ROOT/"config.json", mode=mode)
            with patch.object(engine, "run_experiment", return_value="same_engine") as run:
                self.assertEqual(runner("csv_folder", settings, "new_results"), "same_engine")
                run.assert_called_once_with("csv_folder", settings, "new_results", None)
        with self.assertRaises(ValueError):
            engine.run_report({}, Config(mode="pilot"), "not_created")

    def test_notebook_embeds_the_exact_sources(self):
        import ast

        import nbformat
        notebook = nbformat.read(ROOT/"금융시계열_비교실험_Colab.ipynb", as_version=4)
        nbformat.validate(notebook)
        for name in ("data.py", "plots.py", "experiment.py", "report_assets.py", "config.json"):
            prefix = f"%%writefile {name}\n"
            sources = [c.source for c in notebook.cells if c.cell_type == "code" and c.source.startswith(prefix)]
            self.assertEqual(len(sources), 1)
            self.assertEqual(sources[0][len(prefix):], (ROOT/name).read_text(encoding="utf-8"))
        for cell in notebook.cells:
            if cell.cell_type == "code" and not cell.source.startswith("%"):
                ast.parse(cell.source)


class ReportAssetTests(unittest.TestCase):
    def setUp(self):
        import report_assets
        self.assets = report_assets
        self.temp = tempfile.TemporaryDirectory(dir=TEST_ROOT)
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.report, self.forecast = self.root / "report", self.root / "forecast"
        self.report.mkdir()
        self.forecast.mkdir()
        self.selected = pd.DataFrame([{"asset": "NVDA", "model": "SimpleRNN", "experiment_id": "fixed", "features": "F0_CLOSE",
            "related": "[]", "lookback": 20, "history_years": 1, "MAE_mean": 50., "representative_seed": 42,
            "selected_final": True, "selection_eligible": True, "hidden_size": 32, "num_layers": 1,
            "learning_rate": .001, "batch_size": 32, "epochs": 60, "patience": 8}])
        self.selected.to_csv(self.report / "selected_models.csv", index=False)
        digest = hashlib.sha256((self.report / "selected_models.csv").read_bytes()).hexdigest()
        (self.report / "manifest.json").write_text(json.dumps({"selection_sha256": digest, "config": {"seeds": [42, 123, 2026]}}))
        (self.forecast / "manifest.json").write_text(json.dumps({"selection_sha256": digest}))
        pd.DataFrame([{"asset": "NVDA", "model": "SimpleRNN", "experiment_id": "fixed", "split": "test", "MAE_mean": 60.},
                      {"asset": "NVDA", "model": "SimpleRNN", "experiment_id": "other", "split": "test", "MAE_mean": 1.}]).to_csv(
                          self.report / "model_scores.csv", index=False)

    def export(self, **options):
        with patch.object(self.assets, "make_figures"):
            return self.assets.generate_report_assets(self.report, forecast_folder=self.forecast, **options)

    def test_source_files_unchanged_snapshots_exact_and_tables_numbered(self):
        before = engine.report_files(self.report)
        forecast_before = engine.report_files(self.forecast)
        output = self.export(output_folder=self.root / "assets")
        self.assertEqual(before, engine.report_files(self.report))
        self.assertEqual(forecast_before, engine.report_files(self.forecast))
        self.assertEqual(len(list((output / "tables").glob("*.csv"))), 10)
        self.assertEqual((self.report / "selected_models.csv").read_bytes(),
                         (output / "raw_results/report/selected_models.csv").read_bytes())
        manifest = pd.read_csv(output / "manifest/report_asset_manifest.csv")
        self.assertEqual(manifest.columns.tolist(), self.assets.MANIFEST_COLUMNS)
        provenance = pd.read_csv(output / "manifest/source_files.csv")
        for row in provenance.itertuples():
            self.assertEqual(hashlib.sha256((output / row.snapshot).read_bytes()).hexdigest(), row.sha256)

    def test_no_overwrite_and_no_output_ancestor(self):
        with self.assertRaises(FileExistsError):
            self.export(output_folder=self.report)
        output = self.export()
        before = engine.report_files(output)
        with self.assertRaises(FileExistsError):
            self.export()
        self.assertEqual(before, engine.report_files(output))

    def test_different_report_hash_is_rejected_before_writing(self):
        (self.forecast / "manifest.json").write_text(json.dumps({"selection_sha256": "different"}))
        with self.assertRaisesRegex(ValueError, "동일한 Report"):
            self.export()
        self.assertFalse((self.forecast / "report_assets").exists())

    def test_tampered_selection_rejected(self):
        with (self.report / "selected_models.csv").open("a") as stream:
            stream.write("\n")
        with self.assertRaisesRegex(ValueError, "해시 불일치"):
            self.export()

    def test_official_prediction_is_not_reselected_using_robust_price(self):
        pd.DataFrame([{"asset": "NVDA", "predicted_close": 100., "status": "ok"}]).to_csv(self.forecast / "final_predictions_1014.csv", index=False)
        pd.DataFrame([{"asset": "NVDA", "predicted_close": 80., "status": "ok"}]).to_csv(self.forecast / "robust_predictions_1014.csv", index=False)
        output = self.export()
        table = pd.read_csv(output / "tables/table10_final_predictions.csv").set_index("asset")
        self.assertEqual(table.loc["NVDA", "final_selected_prediction"], 100.)
        self.assertEqual(table.loc["NVDA", "robust_prediction"], 80.)
        self.assertTrue(pd.isna(table.loc["GOLD", "final_selected_prediction"]))
        selected = pd.read_csv(output / "tables/table03_selected_models.csv")
        self.assertEqual(selected.test_MAE.iloc[0], 60.)
        self.assertEqual(selected.validation_MAE.iloc[0], 50.)

    def test_unavailable_forecast_numbers_not_plotted_or_promoted(self):
        pd.DataFrame([{"asset": "NVDA", "predicted_close": 999., "status": "unavailable", "reason": "missing"}]).to_csv(
            self.forecast / "final_predictions_1014.csv", index=False)
        output = self.export()
        table = pd.read_csv(output / "tables/table10_final_predictions.csv")
        self.assertTrue(table.official_prediction.isna().all())
        self.assertTrue(table.final_selected_prediction.isna().all())
        self.assertEqual(table.official_reason.iloc[0], "missing")

    def test_representative_seed_and_experiment_only_no_date_filling(self):
        rows = [{"date": date, "asset": "NVDA", "model": "SimpleRNN", "seed": seed, "experiment_id": trial,
                     "actual": 100., "predicted": float(seed), "naive": 99., "split": "test"}
                for date in ["2026-09-10", "2026-09-12"] for seed in [42, 123] for trial in ["fixed", "other"]]
        frame = self.assets.representative_predictions(pd.DataFrame(rows), self.selected, "NVDA")
        self.assertEqual(frame.seed.to_list(), [42, 42])
        self.assertEqual(frame.experiment_id.to_list(), ["fixed", "fixed"])
        self.assertEqual(frame.date.dt.strftime("%Y-%m-%d").to_list(), ["2026-09-10", "2026-09-12"])
        with self.assertRaisesRegex(ValueError, "날짜 중복"):
            self.assets.representative_predictions(pd.DataFrame(rows + [rows[0]]), self.selected, "NVDA")

    def test_missing_inputs_are_logged_without_fake_figures(self):
        empty = self.root / "empty"
        empty.mkdir()
        output = self.assets.generate_report_assets(report_folder=empty)
        self.assertEqual(len(list((output / "figures").glob("*"))), 0)
        manifest = pd.read_csv(output / "manifest/report_asset_manifest.csv")
        figures = manifest.loc[manifest.type == "figure"]
        self.assertEqual(len(figures), 37)
        self.assertTrue(figures.filename.isna().all())
        self.assertTrue(figures.notes.str.contains("생성 생략").all())

    def test_low_coverage_and_skipped_rows_remain_in_tables_and_plot(self):
        rows = pd.DataFrame([{"asset": "GOLD", "model": "SimpleRNN", "condition": "F0_CLOSE", "MAE_mean": 50.,
                                 "status": "ok", "selection_eligible": True, "validation_usable_samples": 43},
                             {"asset": "GOLD", "model": "SimpleRNN", "condition": "F3_TECHNICAL", "MAE_mean": 30.,
                                 "status": "ok", "selection_eligible": False, "validation_usable_samples": 4},
                             {"asset": "GOLD", "model": "SimpleRNN", "condition": "F2_OHLCV", "MAE_mean": np.nan,
                                 "status": "skipped_pilot", "selection_eligible": False, "validation_usable_samples": 0}])
        rows["features"] = rows.condition
        rows.to_csv(self.report / "feature_compare.csv", index=False)
        output = self.export()
        table = pd.read_csv(output / "tables/table05_feature_compare.csv")
        self.assertEqual(table.validation_usable_samples.to_list(), [43, 4, 0])
        import matplotlib.pyplot as plt
        fig = self.assets.plot_comparison(rows, "GOLD", "condition")
        self.assertEqual(fig.axes[0].patches[1].get_hatch(), "///")
        self.assertEqual(fig.axes[0].patches[1].get_height(), 30.)
        plt.close(fig)

    def test_price_csv_hash_and_cutoff_checked_before_full_price_plot(self):
        prices = self.root / "inputs"
        prices.mkdir()
        csv = prices / "NVDA.csv"
        pd.DataFrame({"Date": ["2026-07-09", "2026-09-10", "2026-10-09", "2026-10-14"],
                      "Price": [100, 101, 102, 999]}).to_csv(csv, index=False)
        digest = hashlib.sha256(csv.read_bytes()).hexdigest()
        pd.DataFrame([{"asset": "NVDA", "file": csv.name, "sha256": digest}]).to_csv(self.report / "data_check.csv", index=False)
        metadata = json.loads((self.report / "manifest.json").read_text())
        metadata["config"].update(train_end="2026-07-09", validation_start="2026-07-10", test_start="2026-09-10", cutoff="2026-10-09")
        (self.report / "manifest.json").write_text(json.dumps(metadata))
        exporter = self.assets.AssetExport(self.root / "price_assets", {"report": self.report})
        import matplotlib.pyplot as plt
        def check_plot(number, name, title, caption, sources, draw, notes=""):
            if number == 1:
                fig = draw()
                self.assertEqual(list(fig.axes[0].lines[0].get_ydata()), [100, 101, 102])
                plt.close(fig)
        with patch.object(exporter, "figure", side_effect=check_plot):
            self.assets.make_figures(exporter, prices)
        self.assertEqual(hashlib.sha256(csv.read_bytes()).hexdigest(), digest)
        csv.write_bytes(csv.read_bytes() + b"\n")
        def check_mismatch(number, name, title, caption, sources, draw, notes=""):
            if number == 1:
                with self.assertRaisesRegex(ValueError, "SHA256"):
                    draw()
        with patch.object(exporter, "figure", side_effect=check_mismatch):
            self.assets.make_figures(exporter, prices)


class SelectionCoverageTests(unittest.TestCase):
    def setUp(self):
        self.settings = Config(mode="test", epochs=1, hidden_size=4, batch_size=256, device="cpu")

    def record(self, name, usable, total=43, mae=50):
        return {"id": name, "status": "ok", "MAE_mean": mae,
                **engine.validation_eligibility(total, usable, self.settings)}

    def test_lower_mae_with_four_samples_is_not_selected(self):
        a, b = self.record("A", 43), self.record("B", 4, mae=30)
        self.assertEqual(engine.choose_best([a, b])["id"], "A")
        self.assertFalse(b["selection_eligible"])
        self.assertEqual(b["selection_reason"], "insufficient_validation_coverage")
        self.assertAlmostEqual(b["validation_coverage_pct"], 400/43)

    def test_threshold_boundaries_and_both_requirements(self):
        for usable, total, eligible in [(20, 20, True), (19, 20, False),
                                        (70, 100, True), (69, 100, False),
                                        (20, 29, False), (20, 28, True), (0, 0, False)]:
            with self.subTest(usable=usable, total=total):
                self.assertEqual(self.record("x", usable, total)["selection_eligible"], eligible)

    def test_missing_or_failed_eligibility_never_falls_back_to_mae(self):
        for row in [{"status": "ok", "MAE_mean": 0}, self.record("bad", 4),
                    {**self.record("failed", 43), "status": "failed"}]:
            with self.assertRaises(UnavailableData):
                engine.choose_best([row])
        a, b = self.record("A", 43), self.record("B", 4, mae=0)
        a.update(test_MAE=999, test_usable_samples=0)
        b.update(test_MAE=0, test_usable_samples=10000)
        self.assertEqual(engine.choose_best([a, b])["id"], "A")

    def test_all_stages_exclude_low_coverage(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            study = engine.Study({}, {}, self.settings, load_config(), Path(temp))
            a = Trial("GOLD", "LSTM")
            b = replace(a, features="F3_TECHNICAL")
            study.trials = {a.id: a, b.id: b}
            rows = {a.id: {**engine.trial_info(a), **self.record("A", 43)},
                    b.id: {**engine.trial_info(b), **self.record("B", 4, mae=30)}}
            with patch.object(study, "evaluate", side_effect=lambda t: rows[t.id]):
                for stage in engine.STAGE_TABLES:
                    chosen, records = study.stage(stage, [("A", a, None), ("B", b, None)], a.id)
                    self.assertEqual(chosen, a)
                    self.assertFalse(records[1]["selected_in_stage"])
                    self.assertEqual(records[1]["MAE_mean"], 30)

    def test_related_single_ranking_excludes_low_coverage_candidate(self):
        ranks = {"TSM": .01, "AMD": 2., "QCOM": 3., "AVGO": 4., "INTC": 5.}
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            study = engine.Study({}, {k: synthetic() for k in ranks}, self.settings, load_config(), Path(temp))
            def evaluate(trial):
                score = ranks[trial.related[0]] if len(trial.related) == 1 else (.5 if len(trial.related) == 3 else 8.)
                count = 4 if trial.related == ("TSM",) else 43
                row = {**engine.trial_info(trial), **self.record("x", count, mae=score)}
                study.trials[trial.id], study.cache[trial.id] = trial, row
                return row
            with patch.object(study, "evaluate", side_effect=evaluate):
                chosen, _ = study.choose_model("NVDA", "LSTM")
            self.assertEqual(chosen.related, ("AMD", "QCOM", "AVGO"))
            tsm = next(r for r in study.stage_rows if r["stage"] == "related_single" and r["condition"] == "TSM")
            self.assertEqual(tsm["status"], "ok")
            self.assertFalse(tsm["selection_eligible"])

    def test_common_dates_are_diagnostic_and_seed_mae_is_averaged(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            study = engine.Study({}, {}, self.settings, load_config(), Path(temp))
            records = [{"experiment_id": "A", **self.record("A", 43)},
                       {"experiment_id": "B", **self.record("B", 4, mae=30)}]
            dates = pd.bdate_range("2026-07-10", periods=43)
            for count in [4, 20]:
                study.predictions = []
                for name, subset in [("A", dates), ("B", dates[-count:])]:
                    for seed, error in [(42, 10), (123, -20), (2026, 30)]:
                        study.predictions.append(pd.DataFrame({"date": subset, "actual": 100., "predicted": 100.+error,
                                                              "seed": seed, "split": "validation", "experiment_id": name}))
                # Test rows must not enter intersections or metrics.
                study.predictions.append(pd.DataFrame({"date": dates, "actual": 1e9, "predicted": 0,
                                                      "seed": 42, "split": "test", "experiment_id": "A"}))
                study.add_common_validation_scores(records)
                for row in records:
                    self.assertEqual(row["common_validation_samples"], count)
                    self.assertEqual(row["common_validation_mae"], 20)
                    self.assertEqual(row["common_validation_sufficient"], count >= 20)
                    self.assertFalse(row["common_validation_used_for_selection"])
                self.assertEqual(engine.choose_best(records)["id"], "A")

    def test_ineligible_condition_still_trains_and_keeps_predictions(self):
        import torch
        torch.set_num_threads(1)
        frame = synthetic(pd.bdate_range("2020-10-01", "2026-10-09"))
        frame.loc["2026-06-19", "volume"] = np.nan
        trial = Trial("GOLD", "LSTM", features="F3_TECHNICAL", epochs=1, hidden_size=4, batch_size=256)
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            study = engine.Study({"GOLD": frame}, {}, self.settings, load_config(), Path(temp))
            with contextlib.redirect_stdout(io.StringIO()):
                row = study.evaluate(trial)
            self.assertEqual(row["run_status"], "ok")
            self.assertFalse(row["selection_eligible"])
            self.assertEqual(row["selection_reason"], "insufficient_validation_coverage")
            self.assertTrue(np.isfinite(row["MAE_mean"]))
            self.assertGreater(len(study.predictions), 0)
            self.assertTrue((Path(temp)/"runs"/trial.id/"seed_42/weights.pt").is_file())


class VolumeWindowTests(unittest.TestCase):
    def setUp(self):
        self.frame = synthetic()
        self.frame.loc[["2026-06-19", "2026-08-01", "2026-09-15"], "volume"] = np.nan
        self.settings = Config(mode="test", epochs=1, device="cpu")
        self.config = load_config()

    def prepare(self, kind, frame=None, **kwargs):
        return prepare_data(self.frame if frame is None else frame,
                            Trial("GOLD", "LSTM", features=kind), self.settings, {}, self.config,
                            **kwargs)

    def test_f0_f1_ignore_missing_volume(self):
        for kind in FEATURE_SETS[:2]:
            a, b = self.prepare(kind, include_test=True), self.prepare(kind, synthetic(), include_test=True)
            np.testing.assert_array_equal(a["X"], b["X"])
            np.testing.assert_array_equal(a["y"], b["y"])
            pd.testing.assert_index_equal(a["dates"], b["dates"])
            self.assertTrue((a["sample_coverage"].dropped_samples == 0).all())

    def test_only_affected_windows_drop_and_targets_keep_original_alignment(self):
        original = self.frame.copy(deep=True)
        for kind in FEATURE_SETS[2:]:
            data = self.prepare(kind, include_test=True)
            features = make_features(self.frame.loc[:self.settings.cutoff], kind)
            candidate_dates = features.loc["2025-07-10":].index
            expected = []
            for date in candidate_dates:
                i = features.index.get_loc(date)
                expected.append(np.isfinite(features.iloc[i-20:i].to_numpy()).all())
            expected = np.asarray(expected)
            pd.testing.assert_index_equal(data["candidate_dates"], candidate_dates)
            np.testing.assert_array_equal(data["usable_mask"], expected)
            pd.testing.assert_index_equal(data["dates"], candidate_dates[expected])
            self.assertTrue(np.isfinite(data["X"]).all())
            self.assertIn(pd.Timestamp("2026-06-19"), data["dates"])  # Target's Volume is not an input.
            self.assertNotIn(pd.Timestamp("2026-06-20"), data["dates"])
            for split, row in data["sample_coverage"].set_index("split").iterrows():
                start, end = {"train": ("2025-07-10", "2026-07-09"),
                              "validation": ("2026-07-10", "2026-09-09"),
                              "test": ("2026-09-10", "2026-10-09")}[split]
                mask = (candidate_dates >= start) & (candidate_dates <= end)
                self.assertEqual(row.total_samples, mask.sum())
                self.assertEqual(row.usable_samples, (mask & expected).sum())
                self.assertEqual(row.dropped_samples, (mask & ~expected).sum())
                self.assertEqual(row.dropped_missing_feature, row.dropped_samples)
                self.assertEqual(row.dropped_external_coverage, 0)
                pd.testing.assert_index_equal(data["dates"][data["masks"][split]], candidate_dates[mask & expected])
            # Inverse scaling must give the consecutive raw input rows, not compressed dates.
            for j, date in enumerate(data["dates"]):
                i = features.index.get_loc(date)
                np.testing.assert_allclose(data["input_scaler"].inverse_transform(data["X"][j]),
                                           features.iloc[i-20:i].to_numpy(), rtol=2e-6, atol=1e-6)
                self.assertEqual(data["actual"][j], self.frame.close.loc[date])
                self.assertEqual(data["previous"][j], self.frame.close.iloc[i-1])
                self.assertEqual(data["input_end_dates"][j], features.index[i-1])
        pd.testing.assert_frame_equal(self.frame, original)

    def test_volume_rolling_propagation_is_not_filled(self):
        frame = synthetic()
        frame.loc["2026-06-19", "volume"] = np.nan
        for kind, dropped in [("F2_OHLCV", 20), ("F3_TECHNICAL", 39)]:
            data = self.prepare(kind, frame, include_test=True)
            self.assertEqual(data["sample_coverage"].dropped_samples.sum(), dropped)
        features = make_features(frame, "F3_TECHNICAL")
        self.assertTrue(features.loc["2026-06-19":"2026-07-08", "volume_ma20_ratio"].isna().all())
        self.assertTrue(np.isfinite(features.loc["2026-07-09", "volume_ma20_ratio"]))
        self.assertTrue(pd.isna(frame.loc["2026-06-19", "volume"]))

    def test_future_volume_does_not_fill_or_change_training_and_validation(self):
        altered = self.frame.copy()
        altered.loc["2026-09-10":, "volume"] = 1e12
        for kind in FEATURE_SETS[2:]:
            a, b = self.prepare(kind), self.prepare(kind, altered)
            pd.testing.assert_index_equal(a["dates"], b["dates"])
            np.testing.assert_array_equal(a["X"], b["X"])
            np.testing.assert_array_equal(a["y"], b["y"])
            np.testing.assert_array_equal(a["input_scaler"].mean_, b["input_scaler"].mean_)
            self.assertEqual(a["scaler_last_date"], "2026-07-09")

    def test_warmup_only_excludes_affected_samples(self):
        frame = synthetic().loc["2025-07-10":]
        for kind, dropped in [("F0_CLOSE", 20), ("F3_TECHNICAL", 40)]:
            data = self.prepare(kind, frame, include_test=True)
            self.assertEqual(data["sample_coverage"].dropped_samples.sum(), dropped)
            self.assertEqual(data["dates"][0], frame.index[dropped])

    def test_zero_validation_and_zero_test_have_specific_reasons_and_audit(self):
        for split, missing_start in [("Validation", "2026-07-09"), ("Test", "2026-09-09")]:
            frame = synthetic()
            frame.loc[missing_start:, "volume"] = np.nan
            with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
                path = Path(temp)/"details/sample_coverage.csv"
                with self.assertRaisesRegex(UnavailableData, f"{split} usable samples = 0.*Volume"):
                    self.prepare("F2_OHLCV", frame, include_test=True, coverage_path=path)
                audit = pd.read_csv(path).set_index("split")
                self.assertEqual(audit.loc[split.lower(), "status"], "unavailable")
                self.assertEqual(audit.loc[split.lower(), "usable_samples"], 0)
            if split == "Test":
                data = self.prepare("F2_OHLCV", frame)  # Test cannot veto model selection.
                row = data["sample_coverage"].set_index("split").loc["test"]
                self.assertEqual(row.status, "not_requested")
                self.assertEqual(row.total_samples, 0)

    def test_coverage_saved_without_duplicate_phases(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            path = Path(temp)/"details/sample_coverage.csv"
            for _ in range(2):
                self.prepare("F3_TECHNICAL", coverage_path=path)
            self.prepare("F3_TECHNICAL", include_test=True, coverage_path=path)
            audit = pd.read_csv(path)
            self.assertEqual(len(audit), 6)
            self.assertEqual(set(audit.phase), {"selection", "test"})
            self.assertTrue((audit.total_samples == audit.usable_samples + audit.dropped_samples).all())

    def test_external_missing_is_separate_and_only_affected_windows_drop(self):
        frame = self.frame.loc[:"2026-10-09"]
        external = synthetic().drop(pd.date_range("2026-07-15", "2026-08-10"))
        trial = Trial("GOLD", "LSTM", features="F2_OHLCV", related=("AMD",))
        data = prepare_data(frame, trial, self.settings, {"AMD": external}, self.config, include_test=True)
        features, _ = merge_related(frame, make_features(frame, trial.features), trial.related, {"AMD": external}, self.config)
        primary, related = [], []
        for date in data["candidate_dates"]:
            i = frame.index.get_loc(date)
            window = features.iloc[i-20:i]
            primary.append(not np.isfinite(window.iloc[:, :5]).all(axis=None))
            related.append(not np.isfinite(window.ext_AMD_return).all())
        primary, related = np.array(primary), np.array(related)
        audit = data["sample_coverage"]
        self.assertEqual(audit.dropped_missing_feature.sum(), primary.sum())
        self.assertEqual(audit.dropped_external_coverage.sum(), related.sum())
        self.assertEqual(audit.dropped_both.sum(), (primary & related).sum())
        self.assertEqual(audit.dropped_samples.sum(), (primary | related).sum())

    def test_actual_gold_f2_f3_sequences_if_available(self):
        path = find_csv(ROOT.parent/"data", self.config).get("GOLD")
        if path is None:
            self.skipTest("Real GOLD.csv is not supplied; no substitute is generated")
        original = path.read_bytes()
        frame, audit = load_csv(path, self.settings.cutoff)
        self.assertEqual(audit["row_count"], len(frame))
        for kind in FEATURE_SETS[2:]:
            data = self.prepare(kind, frame, include_test=True)
            self.assertEqual(data["X"].shape[1], 20)
            self.assertTrue(np.isfinite(data["X"]).all())
            for split in ("train", "validation", "test"):
                self.assertGreater(data["masks"][split].sum(), 0)
            validation = self.prepare(kind, frame)
            for scaler in ("input_scaler", "target_scaler"):
                np.testing.assert_array_equal(validation[scaler].mean_, data[scaler].mean_)
                np.testing.assert_array_equal(validation[scaler].scale_, data[scaler].scale_)
        self.assertEqual(path.read_bytes(), original)


class RobustnessTests(unittest.TestCase):
    def setUp(self):
        self.frame = synthetic().loc[:"2026-09-09"]
        self.config = load_config()
        self.options = self.config["robustness"]
        self.settings = Config(mode="test", epochs=1, hidden_size=4, batch_size=256, device="cpu")
        self.folds = walkforward_folds(self.frame, self.options)

    def predictions(self):
        rows = []
        for fold in self.folds:
            dates = self.frame.loc[fold["validation_start"]:fold["validation_end"]].index
            rows.append(pd.DataFrame({"fold": fold["fold"], "date": dates, "previous": 100.,
                                      "actual": 101., "predicted": 102.}))
        return pd.concat(rows, ignore_index=True)

    def test_folds_chronological_and_scaler_train_only(self):
        for i, fold in enumerate(self.folds):
            self.assertLess(fold["train_end"], fold["validation_start"])
            self.assertLessEqual(fold["validation_end"], "2026-09-09")
            if i:
                self.assertLess(self.folds[i-1]["validation_end"], fold["validation_start"])
            t = Trial("NVDA", "LSTM")
            a = prepare_fold(self.frame, t, self.settings, {}, self.config, fold)
            changed = self.frame.copy()
            changed.loc[fold["validation_start"]:, "close"] *= 10
            b = prepare_fold(changed, t, self.settings, {}, self.config, fold)
            for scaler in ("input_scaler", "target_scaler"):
                np.testing.assert_array_equal(a[scaler].mean_, b[scaler].mean_)
            self.assertFalse(a["masks"]["test"].any())

    def test_test_dates_raise_in_every_selection_transform(self):
        bad = self.predictions()
        bad.loc[0, "date"] = pd.Timestamp("2026-09-10")
        for operation in [lambda: assert_pretest(bad.date), lambda: engine.robust_score(bad, self.folds, self.options),
                          lambda: engine.calibrate_predictions(bad, .5), lambda: engine.combine_predictions([bad])]:
            with self.assertRaisesRegex(RuntimeError, "Test leakage"):
                operation()
        with self.assertRaises(RuntimeError):
            walkforward_folds(synthetic(), self.options)
        with self.assertRaises(RuntimeError):
            prepare_fold(self.frame, Trial("NVDA", "LSTM", related=("AMD",)), self.settings,
                         {"AMD": synthetic()}, self.config, self.folds[0])

    def test_naive_alpha_and_price_ensemble(self):
        raw = self.predictions()
        summary, each = engine.robust_score(raw, self.folds, self.options)
        self.assertTrue((each.naive_MAE == 1).all())
        self.assertEqual(summary["folds_beating_naive"], 0)
        adjusted = engine.calibrate_predictions(raw, .5)
        pd.testing.assert_frame_equal(engine.calibrate_predictions(raw, 1.), raw)
        np.testing.assert_allclose(adjusted.predicted, 100*np.sqrt(1.02))
        better, _ = engine.robust_score(adjusted, self.folds, self.options)
        self.assertLess(better["fold_MAE_mean"], summary["fold_MAE_mean"])
        mixture = engine.combine_predictions([raw], .5)
        np.testing.assert_array_equal(mixture.predicted, np.full(len(raw), 101.))
        perfect, _ = engine.robust_score(mixture, self.folds, self.options)
        self.assertEqual(perfect["fold_MAE_mean"], 0)
        np.testing.assert_allclose(engine.combine_predictions([raw, adjusted]).predicted, (raw.predicted+adjusted.predicted)/2)

    def test_one_insufficient_fold_excludes_condition(self):
        table = self.predictions()
        table = table[(table.fold != 1) | (table.index < 4)]
        summary, each = engine.robust_score(table, self.folds, self.options)
        self.assertEqual(summary["valid_fold_count"], 3)
        self.assertFalse(summary["selection_eligible"])
        self.assertFalse(each.iloc[0].selection_eligible)
        with self.assertRaises(UnavailableData):
            engine.rank_robust([summary], self.options)

    def test_external_fold_alignment_stays_causal(self):
        trial = Trial("NVDA", "LSTM", related=("AMD",))
        fold = self.folds[-1]
        a = prepare_fold(self.frame, trial, self.settings, {"AMD": self.frame}, self.config, fold)
        audit = a["merge_audit"].dropna()
        self.assertTrue((audit.available_utc <= audit.decision_utc).all())
        self.assertTrue((audit.source_date < audit.date).all())
        changed = self.frame.copy()
        changed.loc[fold["validation_start"]:, "close"] *= 5
        b = prepare_fold(self.frame, trial, self.settings, {"AMD": changed}, self.config, fold)
        np.testing.assert_array_equal(a["X"][a["masks"]["train"]], b["X"][b["masks"]["train"]])

    def test_output_cannot_be_report_or_inside_it(self):
        with tempfile.TemporaryDirectory(dir=TEST_ROOT) as temp:
            report = Path(temp)/"report"
            report.mkdir()
            for output in [report, report/"robustness", Path(temp)]:
                with self.assertRaises(ValueError):
                    engine.new_analysis_output(output, report)


class EndToEndTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        import pandas_market_calendars as calendars
        import torch
        torch.set_num_threads(1)
        cls.limits = threadpool_limits(limits=1)
        cls.root = Path(tempfile.mkdtemp(prefix="SYNTHETIC_ONLY_", dir=TEST_ROOT))
        cls.files = {}
        for asset, calendar in (("NVDA", "NASDAQ"), ("GOLD", "CMEGlobex_Gold"), ("BTC", None)):
            dates = (pd.date_range("2020-10-01", "2026-10-14") if calendar is None else
                     calendars.get_calendar(calendar).valid_days("2020-10-01", "2026-10-14").tz_localize(None))
            cls.files[asset] = cls.root / f"{asset}.csv"
            frame = synthetic(dates)
            if asset == "GOLD":
                frame.loc["2026-06-19", "open"] = frame.loc["2026-06-19", "high"] * 1.01
                frame.loc["2026-09-23", "low"] = frame.loc["2026-09-23", "close"] * 1.001
                frame.loc["2026-09-23", "open"] = frame.loc["2026-09-23", "high"]
                frame.loc["2026-06-19", "volume"] = np.nan
            save_csv(frame, cls.files[asset])
        cls.settings = Config(mode="test", epochs=1, patience=1, hidden_size=4, batch_size=256, device="cpu")
        cls.report = cls.root / "report"
        log = io.StringIO()
        with contextlib.redirect_stdout(log):
            engine.run_experiment(cls.files, cls.settings, cls.report)
        (cls.root/"synthetic_run.log").write_text(log.getvalue(), encoding="utf-8")

    @classmethod
    def tearDownClass(cls):
        cls.limits.restore_original_limits()
        print(f"\nSynthetic QA output (NOT submission): {cls.root}")

    def test_required_outputs_and_42_figures(self):
        required = ["data_check", "model_scores", "feature_compare", "related_compare", "lookback_compare",
                    "history_compare", "selected_models", "test_predictions", "all_predictions_1014",
                    "final_predictions_1014", "details/scores_each_run", "details/related_single",
                    "details/controlled_models", "details/best_per_model", "details/naive_scores",
                    "details/all_run_predictions", "details/train_correlations", "details/ohlc_warnings",
                    "details/sample_coverage"]
        for name in required:
            self.assertTrue((self.report/f"{name}.csv").is_file(), name)
        for name in ("manifest.json", "observations.md"):
            self.assertTrue((self.report/name).is_file(), name)
        self.assertFalse(list(self.root.rglob("report_draft.md")))
        self.assertEqual(len(list(self.report.rglob("*.png"))), 42)
        self.assertEqual(len(list(self.report.rglob("*.svg"))), 42)
        future = pd.read_csv(self.report/"all_predictions_1014.csv")
        self.assertEqual(len(future), 12)
        self.assertTrue(future.predicted_close.isna().all())

    def test_seed_counts_and_missing_r5(self):
        summary = pd.read_csv(self.report/"model_scores.csv")
        ok = summary[summary.status == "ok"]
        self.assertTrue((ok.loc[ok.model != "LinearRegression", "n_runs"] == 3).all())
        self.assertTrue((ok.loc[ok.model == "LinearRegression", "n_runs"] == 1).all())
        self.assertTrue(ok.loc[ok.model == "LinearRegression", "MAE_std"].isna().all())
        breadth = pd.read_csv(self.report/"related_compare.csv")
        self.assertTrue((breadth.loc[breadth.condition == "R5", "status"] == "skipped_missing_data").all())

    def test_report_continues_and_records_original_ohlc_warnings(self):
        audit = pd.read_csv(self.report/"data_check.csv").set_index("asset")
        self.assertEqual(audit.loc["GOLD", "ohlc_warning_count"], 2)
        self.assertEqual(audit.loc["GOLD", "open_outside_range_count"], 1)
        self.assertEqual(audit.loc["GOLD", "close_outside_range_count"], 1)
        warnings = pd.read_csv(self.report/"details/ohlc_warnings.csv", float_precision="round_trip")
        self.assertEqual(len(warnings), 2)
        self.assertEqual(set(warnings.asset), {"GOLD"})
        frame, _ = load_csv(self.files["GOLD"], "2026-10-09")
        for row in warnings.itertuples():
            for column in ("open", "high", "low", "close"):
                self.assertEqual(getattr(row, column), frame.loc[row.date, column])
        self.assertEqual(json.loads((self.report/"manifest.json").read_text())["status"], "completed")

    def test_pilot_uses_same_ohlc_warning_policy(self):
        output = self.root/"pilot_ohlc"
        with contextlib.redirect_stdout(io.StringIO()):
            engine.run_pilot(self.files, replace(self.settings, mode="pilot", epochs=3), output)
        self.assertEqual(json.loads((output/"manifest.json").read_text())["status"], "completed")
        pd.testing.assert_frame_equal(pd.read_csv(self.report/"details/ohlc_warnings.csv"),
                                      pd.read_csv(output/"details/ohlc_warnings.csv"))
        pd.testing.assert_frame_equal(pd.read_csv(self.report/"data_check.csv"),
                                      pd.read_csv(output/"data_check.csv"))
        coverage = pd.read_csv(output/"details/sample_coverage.csv")
        gold = coverage[(coverage.asset == "GOLD") & (coverage.feature_set == "F3_TECHNICAL")
                        & (coverage.phase == "selection") & (coverage.split != "test")]
        self.assertFalse(gold.empty)
        self.assertTrue((gold.status == "ok").all())
        self.assertTrue((gold.dropped_missing_feature > 0).any())

    def test_final_choice_is_validation_minimum(self):
        selection = pd.read_csv(self.report/"selected_models.csv")
        self.assertTrue(selection.selection_eligible.all())
        self.assertTrue((selection.validation_usable_samples >= 20).all())
        self.assertTrue((selection.validation_coverage_pct >= 70).all())
        for _, group in selection.groupby("asset"):
            self.assertEqual(group.loc[group.selected_final, "MAE_mean"].iloc[0], group.MAE_mean.min())

    def test_forecast_refit_keeps_report_unchanged(self):
        before = {p.relative_to(self.report).as_posix(): p.read_bytes() for p in self.report.rglob("*.csv")}
        result = engine.run_forecast(self.report, self.files, replace(self.settings, as_of_utc="2026-10-14T12:30:00Z"), self.root/"forecast_refit")
        future = result["future"]
        self.assertTrue((future.status == "ok").all(), future[["asset", "model", "reason"]].to_string())
        self.assertTrue((future.latest_confirmed_date == "2026-10-13").all())
        self.assertTrue((future.horizon == 1).all())
        self.assertEqual(len(future[future.selected_final]), 3)
        neural = future[future.model != "LinearRegression"]
        seeds = neural[[f"seed_prediction_{s}" for s in (42, 123, 2026)]]
        np.testing.assert_allclose(neural.predicted_close, seeds.mean(axis=1))
        np.testing.assert_allclose(neural.seed_std, seeds.std(axis=1, ddof=0))
        self.assertTrue((neural.seed_count == 3).all())
        self.assertTrue((future.loc[future.model == "LinearRegression", "seed_count"] == 1).all())
        self.assertTrue((self.root/"forecast_refit/forecast_diagnostics_1014.csv").is_file())
        self.assertEqual(before, {p.relative_to(self.report).as_posix(): p.read_bytes() for p in self.report.rglob("*.csv")})
        self.assertEqual(len(list((self.root/"forecast_refit"/"figures").rglob("*.png"))), 42)
        coverage = pd.read_csv(self.root/"forecast_refit/details/sample_coverage.csv")
        self.assertEqual(set(coverage.phase), {"refit"})
        self.assertTrue((coverage.loc[coverage.split == "train", "status"] == "ok").all())
        pd.testing.assert_frame_equal(pd.read_csv(self.report/"details/ohlc_warnings.csv"),
                                      pd.read_csv(self.root/"forecast_refit/details/ohlc_warnings.csv"))

    def test_forecast_never_reselects_or_uses_new_hyperparameters(self):
        settings = replace(self.settings, hidden_size=999, learning_rate=.7, forecast_refit=False, as_of_utc="2026-10-14T12:30:00Z")
        with patch.object(engine, "choose_best", side_effect=AssertionError("selection forbidden")):
            result = engine.run_forecast(self.report, self.files, settings, self.root/"forecast_frozen")
        self.assertTrue((result["future"].status == "ok").all())

    def test_forecast_execution_clock_does_not_change_inputs_or_values(self):
        results = []
        before = engine.report_files(self.report)
        for i, stamp in enumerate(("2026-10-14T00:00:00Z", "2026-10-14T12:30:00Z", "2026-10-15T00:00:00Z")):
            settings = replace(self.settings, forecast_refit=False, as_of_utc=stamp)
            result = engine.run_forecast(self.report, self.files, settings, self.root/f"clock_independent_{i}")
            future = result["future"].sort_values(["asset", "model"]).reset_index(drop=True)
            self.assertTrue(future.status.eq("ok").all())
            self.assertTrue(future.last_confirmed_target_date.eq("2026-10-13").all())
            results.append(future[["asset", "model", "predicted_close", "last_confirmed_target_date", "last_confirmed_related_dates"]])
        for other in results[1:]:
            pd.testing.assert_frame_equal(results[0], other, check_exact=True)
        self.assertEqual(before, engine.report_files(self.report))

    def test_insufficient_latest_data_never_fabricates_future_features(self):
        files = {}
        for asset, path in self.files.items():
            frame = pd.read_csv(path)
            frame = frame[pd.to_datetime(frame.Date) < pd.Timestamp("2026-10-13")]
            files[asset] = self.root/f"short_{asset}.csv"
            frame.to_csv(files[asset], index=False)
        settings = replace(self.settings, as_of_utc="2026-10-15T00:00:00Z", forecast_refit=False)
        result = engine.run_forecast(self.report, files, settings, self.root/"forecast_missing_last_day")
        self.assertTrue(result["future"].predicted_close.isna().all())
        self.assertFalse((result["future"].status == "ok").any())

    def test_tampered_selection_rejected(self):
        path = self.report/"selected_models.csv"
        original = path.read_bytes()
        try:
            path.write_bytes(original+b"\n")
            with self.assertRaises(ValueError):
                engine.check_report(self.report, allow_test=True)
        finally:
            path.write_bytes(original)

    def test_synthetic_report_cannot_be_production_forecast_source(self):
        with self.assertRaises(ValueError):
            engine.check_report(self.report)
        manifest = json.loads((self.report/"manifest.json").read_text())
        self.assertEqual(manifest["status"], "completed")

    def test_robustness_and_robust_forecast_smoke(self):
        before = engine.report_files(self.report)
        output = self.root/"robustness"
        log = io.StringIO()
        with contextlib.redirect_stdout(log):
            result = engine.run_robustness(self.report, self.files, self.settings, output)
        (self.root/"robustness_smoke.log").write_text(log.getvalue(), encoding="utf-8")
        self.assertEqual(result["manifest"]["status"], "completed")
        self.assertEqual(set(result["selection"].asset), set(engine.SOURCES))
        self.assertEqual(before, engine.report_files(self.report))
        for name in ["walkforward_scores", "walkforward_each_fold", "naive_comparison", "calibration_compare",
                     "ensemble_compare", "seed_forecast_compare", "robust_selected_models"]:
            self.assertTrue((output/f"{name}.csv").is_file())
        self.assertEqual(len(list((output/"figures").rglob("*.png"))), 18)
        p = pd.read_csv(output/"details/validation_predictions.csv", parse_dates=["date"])
        self.assertLess(p.date.max(), pd.Timestamp("2026-09-10"))
        frozen = engine.report_files(output)
        with patch.object(engine, "rank_robust", side_effect=AssertionError("no new robust selection")):
            forecast = engine.run_forecast(self.report, self.files, replace(self.settings, as_of_utc="2026-10-15T00:00:00Z"),
                                           self.root/"forecast_robust", output)
        self.assertTrue((forecast["robust"].status == "ok").all(), forecast["robust"].reason.to_list())
        self.assertEqual(frozen, engine.report_files(output))
        self.assertEqual(before, engine.report_files(self.report))
        from report_assets import generate_report_assets
        with patch.object(engine, "train_model", side_effect=AssertionError("export must not train")), \
                patch.object(engine, "choose_best", side_effect=AssertionError("export must not select")):
            assets = generate_report_assets(self.report, output, self.root / "forecast_robust",
                                            self.root / "report_assets", self.root)
        self.assertEqual(len(list((assets / "figures").glob("*.png"))), 37)
        self.assertEqual(len(list((assets / "figures").glob("*.svg"))), 37)
        self.assertEqual(len(list((assets / "tables").glob("*.csv"))), 10)
        self.assertEqual(frozen, engine.report_files(output))
        self.assertEqual(before, engine.report_files(self.report))
        summary = pd.read_csv(assets / "tables/table09_robustness_summary.csv")
        self.assertTrue(summary.best_alpha.str.contains("alpha").all())
        manifest = pd.read_csv(assets / "manifest/report_asset_manifest.csv")
        self.assertTrue(manifest.filename.notna().all())


if __name__ == "__main__":
    unittest.main(verbosity=2)
