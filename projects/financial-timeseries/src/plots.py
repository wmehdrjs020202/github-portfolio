"""종목별 14가지 그래프를 PNG와 SVG로 저장합니다."""

import numpy as np
import pandas as pd

from data import MODELS, history_start

COLORS = dict(zip(MODELS, ("#2563eb", "#ea580c", "#059669", "#9333ea")))
FIGURES = ["01_data_split", "02_rnn_loss", "03_lstm_loss", "04_gru_loss",
           "05_feature_ablation", "06_related_single", "07_related_breadth", "08_lookback",
           "09_history", "10_controlled_models", "11_best_per_model", "12_test_predictions",
           "13_absolute_error", "14_train_correlations"]


def plot_robustness(output, recommendations):
    import matplotlib.pyplot as plt
    each = pd.read_csv(output/"walkforward_each_fold.csv")
    calibration = pd.read_csv(output/"calibration_compare.csv")
    ensembles = pd.read_csv(output/"ensemble_compare.csv")
    predictions = pd.read_csv(output/"details/validation_predictions.csv", parse_dates=["date"])
    for asset in ("NVDA", "GOLD", "BTC"):
        folder = output/"figures"/asset
        folder.mkdir(parents=True, exist_ok=True)
        raw = calibration[(calibration.asset == asset) & (calibration.alpha == 1)]
        folds = each[each.experiment_id.isin(raw.experiment_id)]
        def save(fig, name, asset=asset, folder=folder):
            fig.suptitle(f"{asset} | pre-Test walk-forward")
            fig.savefig(folder/f"{name}.png", dpi=140, bbox_inches="tight")
            fig.savefig(folder/f"{name}.svg", bbox_inches="tight")
            plt.close(fig)
        fig, ax = plt.subplots(figsize=(8, 4), layout="constrained")
        for model, group in folds.groupby("model"):
            ax.plot(group.fold, group.MAE, marker="o", label=model)
        ax.set(xlabel="Fold", ylabel="MAE (USD)")
        ax.legend()
        save(fig, "01_fold_model_mae")
        fig, ax = plt.subplots(figsize=(8, 4), layout="constrained")
        means = folds.groupby("model")[["MAE", "naive_MAE"]].mean()
        means.plot.bar(ax=ax, rot=0)
        ax.set(ylabel="MAE (USD)")
        save(fig, "02_model_vs_naive")
        fig, ax = plt.subplots(figsize=(8, 4), layout="constrained")
        ax.bar(raw.model, raw.fold_MAE_mean, yerr=raw.fold_MAE_std, capsize=4)
        ax.set(ylabel="Fold mean MAE +/- population std")
        save(fig, "03_mean_mae_std")
        fig, ax = plt.subplots(figsize=(8, 4), layout="constrained")
        for model, group in calibration[calibration.asset == asset].groupby("model"):
            ax.plot(group.alpha, group.fold_MAE_mean, marker="o", label=model)
        ax.set(xlabel="Alpha", ylabel="Mean MAE (USD)")
        ax.legend()
        save(fig, "04_calibration")
        fig, ax = plt.subplots(figsize=(9, 4), layout="constrained")
        rows = ensembles[ensembles.asset == asset]
        ax.bar(rows.ensemble_type, rows.fold_MAE_mean, yerr=rows.fold_MAE_std, capsize=4)
        ax.set(ylabel="Mean MAE +/- std")
        ax.tick_params(axis="x", rotation=20)
        save(fig, "05_ensemble")
        if asset == "NVDA":
            original = next(r["original_experiment_id"] for r in recommendations if r["asset"] == asset)
            data = predictions[predictions.experiment_id == original]
            rows = max(2, (int(each.fold.max())+1)//2)
            fig, axes = plt.subplots(rows, 2, figsize=(11, 3.5*rows), layout="constrained")
            for ax, (fold, group) in zip(axes.ravel(), data.groupby("fold")):
                ax.plot(group.date, group.actual, label="Actual")
                ax.plot(group.date, group.predicted, label="Original configuration")
                ax.set(title=f"Fold {fold}", ylabel="Close (USD)")
                ax.tick_params(axis="x", rotation=25)
                ax.legend(fontsize=8)
            save(fig, "06_predicted_actual")
            fig, ax = plt.subplots(figsize=(6, 5), layout="constrained")
            ax.scatter(100*(data.actual/data.previous-1), 100*(data.predicted/data.previous-1), s=12)
            ax.axhline(0, color="grey", linewidth=.6)
            ax.axvline(0, color="grey", linewidth=.6)
            ax.set(xlabel="Actual return (%)", ylabel="Predicted return (%)")
            save(fig, "07_returns")
            fig, ax = plt.subplots(figsize=(8, 4), layout="constrained")
            ranked = folds.copy()
            ranked["rank"] = ranked.groupby("fold").MAE.rank(method="min")
            for model, group in ranked.groupby("model"):
                ax.plot(group.fold, group["rank"], marker="o", label=model)
            ax.invert_yaxis()
            ax.set(xlabel="Fold", ylabel="MAE rank")
            ax.legend()
            save(fig, "08_fold_ranking")


def plot_results(study, selected, summary, predictions, correlations):
    import matplotlib.dates as mdates
    import matplotlib.pyplot as plt

    settings, output = study.settings, study.output
    plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 10,
                         "axes.spines.top": False, "axes.spines.right": False})

    def save(fig, folder, name):
        if settings.mode != "report":
            label = "SYNTHETIC - TEST ONLY" if settings.mode == "test" else "PILOT - NOT FOR SUBMISSION"
            fig.text(.5, -.02, label, color="#b91c1c", ha="center", weight="bold")
        fig.savefig(folder / f"{name}.png", dpi=170, bbox_inches="tight")
        fig.savefig(folder / f"{name}.svg", bbox_inches="tight")
        plt.close(fig)

    def comparison(table, title, folder, name):
        conditions = list(dict.fromkeys(table.condition))
        fig, ax = plt.subplots(figsize=(max(9, len(conditions)*1.35), 4.5), layout="constrained")
        x = np.arange(len(conditions))
        any_values = False
        for mi, model in enumerate(MODELS):
            means, stds = [], []
            for condition in conditions:
                rows = table[(table.model == model) & (table.condition == condition)]
                r = rows.iloc[0] if len(rows) else None
                valid = r is not None and r.status == "ok" and pd.notna(r.get("MAE_mean"))
                means.append(float(r.MAE_mean) if valid else np.nan)
                stds.append(float(r.get("MAE_std", 0)) if valid and pd.notna(r.get("MAE_std", np.nan)) else 0.)
            pos = x + (mi-1.5)*.19
            ax.bar(pos, means, .18, yerr=stds, capsize=2, label=model, color=COLORS[model])
            for p, val in zip(pos, means):
                if np.isnan(val):
                    ax.text(p, .015, "x", transform=ax.get_xaxis_transform(), ha="center", color="gray")
                else:
                    any_values = True
        ax.set_xticks(x, conditions, rotation=20, ha="right")
        ax.set(title=title, ylabel="Validation MAE (USD); mean +/- seed SD")
        ax.legend(ncol=2, fontsize=8)
        ax.text(0, -.28, "x = skipped/unavailable (see CSV reasons). LR is deterministic. Later stages hold each model's incumbent fixed.",
                transform=ax.transAxes, fontsize=8)
        if not any_values:
            ax.set_ylim(0, 1)
            ax.text(.5, .5, "No available experiment results", transform=ax.transAxes, ha="center")
        save(fig, folder, name)

    def model_plot(table, title, folder, name, asset):
        fig, axes = plt.subplots(1, 2, figsize=(12, 4.5), layout="constrained")
        for ax, split in zip(axes, ("validation", "test")):
            rows = table[table.split == split].set_index("model").reindex(MODELS)
            means = rows.MAE_mean.to_numpy(dtype=float)
            sd = rows.MAE_std.fillna(0).to_numpy(dtype=float) if "MAE_std" in rows else np.zeros(4)
            x = np.arange(4)
            ax.bar(x, means, yerr=sd, capsize=3, color=[COLORS[m] for m in MODELS])
            p = predictions[(predictions.asset == asset) & (predictions.split == split)].drop_duplicates("date")
            if len(p):
                ax.axhline(np.abs(p.actual-p.naive).mean(), color="gray", linestyle="--", label="Naive MAE")
            for i, value in enumerate(means):
                if np.isfinite(value):
                    ax.annotate(f"{value:.3g}", (i, value+sd[i]), xytext=(0, 4), textcoords="offset points", ha="center", fontsize=8)
            ax.set_xticks(x, MODELS, rotation=18, ha="right")
            ax.set(title=split, ylabel="MAE (USD); mean +/- seed SD")
            ax.margins(y=.2)
            ax.legend(fontsize=8)
        fig.suptitle(title)
        save(fig, folder, name)

    for asset, frame in study.prices_by_asset.items():
        folder = output / "figures" / asset
        folder.mkdir(parents=True, exist_ok=True)
        choices = selected[selected.asset == asset]
        fig, ax = plt.subplots(figsize=(11, 4), layout="constrained")
        ax.plot(frame.index, frame.close, color="#334155", lw=1)
        earliest = max(frame.index[0], history_start(max(settings.history_years), settings.train_end))
        ax.axvspan(earliest, pd.Timestamp(settings.train_end), color="#94a3b8", alpha=.12, label="Candidate train pool; each trial restricts history")
        ax.axvspan(pd.Timestamp(settings.validation_start), pd.Timestamp(settings.test_start), color="#fbbf24", alpha=.23, label="Validation")
        ax.axvspan(pd.Timestamp(settings.test_start), pd.Timestamp(settings.cutoff), color="#38bdf8", alpha=.2, label="Test")
        ax.set(title=f"{asset} | prices and fixed evaluation boundaries", ylabel="Close (USD)")
        ax.legend(fontsize=8)
        save(fig, folder, FIGURES[0])

        for i, model in enumerate(MODELS[:3]):
            row = choices[choices.model == model].iloc[0]
            fig, ax = plt.subplots(figsize=(9, 4.5), layout="constrained")
            for seed, color in zip(study.seeds(model), ("#2563eb", "#ea580c", "#059669")):
                h = pd.read_csv(output / "runs" / row.experiment_id / f"seed_{seed}" / "loss.csv")
                ax.plot(h.epoch, h.train_loss, color=color, label=f"Train seed {seed}")
                ax.plot(h.epoch, h.validation_loss, color=color, linestyle="--", label=f"Validation seed {seed}")
            ax.set(title=f"{asset} | {model} | validation-selected configuration", xlabel="Epoch", ylabel="Standardized return MSE")
            ax.legend(ncol=2, fontsize=8)
            save(fig, folder, FIGURES[i+1])

        stages = pd.DataFrame([r for r in study.stage_rows if r["asset"] == asset])
        for stage, title, name in [("feature", "Feature ablation", FIGURES[4]),
                                   ("related_single", "Single related asset; validation only", FIGURES[5]),
                                   ("related_breadth", "Related asset breadth", FIGURES[6]),
                                   ("lookback", "Lookback: number of observations", FIGURES[7]),
                                   ("history", "Training target history length", FIGURES[8])]:
            comparison(stages[stages.stage == stage], f"{asset} | {title}", folder, name)
        controlled = pd.read_csv(output / "details/controlled_models.csv")
        best = pd.read_csv(output / "details/best_per_model.csv")
        model_plot(controlled[controlled.asset == asset], f"{asset} | controlled: F0, W{settings.base_lookback}, {settings.base_history_years}y, R0", folder, FIGURES[9], asset)
        model_plot(best[best.asset == asset], f"{asset} | best per model (different validation-selected settings)", folder, FIGURES[10], asset)

        test = predictions[(predictions.asset == asset) & (predictions.split == "test")]
        for name, error in ((FIGURES[11], False), (FIGURES[12], True)):
            fig, ax = plt.subplots(figsize=(12, 4.8), layout="constrained")
            actual = frame.loc[settings.test_start:settings.cutoff, "close"]
            naive = frame.close.shift(1).reindex(actual.index)
            if not error:
                ax.plot(actual.index, actual, color="black", lw=2.3, label="Actual", zorder=5)
            ax.plot(actual.index, np.abs(naive-actual) if error else naive, color="gray", linestyle="--", label="Naive")
            for row in choices.itertuples():
                p = test[(test.experiment_id == row.experiment_id) & (test.seed == row.representative_seed)]
                if len(p):
                    ax.plot(p.date, np.abs(p.predicted-p.actual) if error else p.predicted, color=COLORS[row.model], label=row.model)
            ax.set(title=f"{asset} | {'absolute error' if error else 'rolling one-step predictions'} | fixed representative seed 42", ylabel="Absolute error (USD)" if error else "Close (USD)", xlabel="Target date")
            ax.xaxis.set_major_formatter(mdates.DateFormatter("%m-%d"))
            ax.legend(ncol=3, fontsize=8)
            save(fig, folder, name)

        corr = correlations[correlations.asset == asset].pivot(index="row", columns="column", values="correlation")
        fig, ax = plt.subplots(figsize=(8, 6), layout="constrained")
        im = ax.imshow(corr.to_numpy(), vmin=-1, vmax=1, cmap="RdBu_r")
        labels = [str(c).replace("ext_", "").replace("_return", "") for c in corr.columns]
        ax.set_xticks(range(len(corr)), labels, rotation=30, ha="right")
        ax.set_yticks(range(len(corr)), [str(c).replace("ext_", "").replace("_return", "") for c in corr.index])
        for i in range(len(corr)):
            for j in range(len(corr)):
                value = corr.iloc[i, j]
                ax.text(j, i, f"{value:.2f}" if np.isfinite(value) else "N/A", ha="center", va="center", color="white" if abs(value) > .55 else "black")
        ax.set_title(f"{asset} | train-only aligned return correlations\nReference only; ranking uses validation MAE")
        if len(corr) == 1:
            ax.set_xlabel("Related CSVs unavailable; target self-correlation only")
        fig.colorbar(im, ax=ax)
        save(fig, folder, FIGURES[13])
