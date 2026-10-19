"""원본 Python 파일과 config.json을 그대로 넣어 Colab 노트북을 만듭니다."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent
cells = []


def add(kind, source, **metadata):
    cell = {"cell_type": kind, "id": hashlib.sha256((str(len(cells))+source).encode()).hexdigest()[:12],
            "metadata": metadata, "source": source.splitlines(keepends=True)}
    if kind == "code":
        cell.update(execution_count=None, outputs=[])
    cells.append(cell)


add("markdown", """# 금융 시계열 비교 실험

NVDA · Gold Futures · BTC/USD를 4개 모델로 예측합니다.

**순서: CSV 준비 → Colab 열기 → Pilot 실행 → 결과 확인 → Report 실행 → 최신 CSV 업로드 → Forecast 실행 → 제출 파일 확인.**
완료된 Report가 있으면 robustness → forecast_only만 실행합니다.

- `pilot`: 코드가 동작하는지 짧게 확인합니다. 제출용 성능이 아닙니다.
- `report`: 전체 비교 실험입니다. 이름은 report지만 보고서 문장을 자동 작성하지 않습니다.
- `forecast_only`: Report에서 고른 설정을 유지하고 10/14 예측값만 갱신합니다.
- `robustness`: Test 이전 4개 fold로 추가 비교합니다. 기존 Report는 보존합니다.

Train(학습): ~07/09, Validation(모델 선택): 07/10~09/09, Test(최종 성능 확인): 09/10~10/09.
실제 CSV를 사용해야 하며 없는 성능이나 가격을 만들지 않습니다.
""")
add("markdown", """## 1. 이 셀은 패키지를 설치합니다.

왼쪽 ▶ 버튼을 누르세요. 설치가 끝나면 다음 셀로 이동합니다. 처음 한 번만 실행하면 됩니다.
""")
add("code", "%pip -q install 'numpy>=1.26' 'pandas>=2.1' 'scikit-learn>=1.4' 'torch>=2.2' 'matplotlib>=3.8' 'pandas_market_calendars>=5.0' 'threadpoolctl>=3.1'\n")
add("markdown", """## 2. 실행 모드를 선택합니다.

**직접 바꿀 설정은 아래 네 줄뿐입니다.** 처음에는 그대로 실행하세요.
완료된 Report가 있으면 robustness를 사용합니다. 기존 Report를 다시 실행하지 않습니다.
Pilot이 성공한 뒤 MODE를 `report`로 바꾸고 이 셀을 다시 실행한 다음 **6번 실행 셀부터** 진행하세요.
최종 예측은 CSV를 업데이트한 뒤 MODE를 `forecast_only`로 바꿉니다.

- DATA_FOLDER: 업로드한 CSV를 보관할 폴더. 기본값을 그대로 쓰세요.
- REPORT_FOLDER: 완성된 Report 결과 폴더. 새 세션에서는 None으로 두고 Report ZIP을 복원하세요.
- REFIT: 같은 모델 설정으로 최신 과거 데이터에 재학습할지 여부. 기본 True를 유지하세요.
""")
add("code", """MODE = 'robustness'  # 'pilot' / 'report' / 'robustness' / 'forecast_only'
DATA_FOLDER = '/content/data'
REPORT_FOLDER = None  # 같은 세션이면 완료된 Report 경로, 새 세션이면 None
REFIT = True
""")
for name, explanation in (("data.py", "CSV를 읽고 학습용 데이터를 준비"),
                          ("plots.py", "결과 그래프를 생성"),
                          ("experiment.py", "모델을 학습하고 비교 실험을 실행"),
                          ("report_assets.py", "저장된 결과에서 보고서용 그림·표를 정리"),
                          ("config.json", "날짜·seed·입력 길이·학습 설정을 보관")):
    add("markdown", f"### 이 셀은 {name} 파일을 저장합니다.\n\n{explanation}하는 파일입니다. 내용을 고치지 말고 ▶만 누르세요.\n")
    add("code", f"%%writefile {name}\n"+(ROOT/name).read_text(encoding="utf-8"), cellView="form")
add("markdown", """## 3. 이 셀은 실행 코드를 불러옵니다.

내용을 고치지 말고 ▶를 누르세요. 데이터와 Report ZIP을 안전한 폴더에 푸는 준비도 함께 합니다.
""")
add("code", """import importlib
import io
import shutil
import zipfile
from datetime import datetime
from pathlib import Path

import experiment
import pandas as pd
import plots
import torch
from google.colab import files
from IPython.display import Image, Markdown, display

import data

importlib.reload(data)
importlib.reload(plots)
exp = importlib.reload(experiment)
ROBUSTNESS_FOLDER = globals().get('ROBUSTNESS_FOLDER', None)

def unpack_zip(content, folder, csv_only=False):
    folder = Path(folder).resolve()
    folder.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(io.BytesIO(content)) as archive:
        for entry in archive.infolist():
            path = (folder / entry.filename).resolve()
            if folder not in path.parents:
                raise ValueError('ZIP 경로가 지정 폴더를 벗어납니다.')
            if not csv_only or path.suffix.lower() == '.csv':
                archive.extract(entry, folder)

print('준비 완료')
""")
add("markdown", """## 4. 여기에 CSV를 업로드합니다.

▶ → 파일 선택 → CSV를 함께 선택합니다. 하위 폴더가 있다면 **data 폴더를 ZIP으로 압축해서 하나만 업로드**해도 됩니다.

- 필수: NVDA.csv, GOLD.csv, BTC.csv 또는 BITCOIN.csv
- NVDA 관련: AMD, AVGO, TSM, INTC, QCOM의 CSV
- GOLD 관련: SILVER, PLATINUM, COPPER, DXY, US10Y의 CSV
- BTC 관련: ETH, SOL, BNB, XRP, DOGE의 CSV

같은 종목의 파일이 두 개이면 중단합니다. 최신 ZIP을 다시 올릴 때 같은 이름·폴더 구조를 사용하세요.
가능하면 2020-10-01부터 받아야 이전 문맥을 포함한 5년 학습을 비교할 수 있습니다.
Report는 10/09까지, Forecast는 확정된 10/13까지 필요합니다. 원본 숫자는 수정하지 않습니다.
""")
add("code", """data_folder = Path(DATA_FOLDER)
data_folder.mkdir(parents=True, exist_ok=True)
uploaded = files.upload()
for filename, content in uploaded.items():
    if filename.lower().endswith('.zip'):
        unpack_zip(content, data_folder, csv_only=True)
    elif filename.lower().endswith('.csv'):
        (data_folder / Path(filename).name).write_bytes(content)
config = exp.load_config('config.json')
input_files = exp.find_csv(data_folder, config)
missing = [asset for asset in config['targets'] if asset not in input_files]
if missing:
    raise FileNotFoundError(f'필수 CSV가 없습니다: {missing}')
display(pd.DataFrame([{'종목': asset, '파일': str(path)} for asset, path in input_files.items()]))
""")
add("markdown", """## 5. 저장한 Report를 복원합니다.

Pilot/Report에서는 그냥 ▶를 누르면 건너뜁니다.
robustness/forecast_only에서 REPORT_FOLDER=None이면 완료된 공식 Report ZIP 하나를 선택하세요.
2026-10-14에 확인한 기존 Report 버전을 지원합니다. 원본 선택표·성적은 변경하지 않습니다.
새 세션의 forecast_only에서는 다음 업로드 창에 robustness 결과 ZIP을 올립니다.
robustness ZIP이 없으면 취소하면 됩니다. 이 경우 공식 예측만 계산합니다.
""")
add("code", """if MODE in ('robustness', 'forecast_only'):
    if REPORT_FOLDER is None:
        uploaded_report = files.upload()
        archives = [(name, content) for name, content in uploaded_report.items() if name.lower().endswith('.zip')]
        if len(archives) != 1:
            raise ValueError('완성된 Report ZIP 하나를 선택하세요.')
        restored = Path('/content') / f'restored_report_{datetime.now():%Y%m%d_%H%M%S_%f}'
        unpack_zip(archives[0][1], restored)
        manifests = [p for p in restored.rglob('manifest.json') if 'raw_results' not in p.relative_to(restored).parts]
        if len(manifests) != 1:
            raise ValueError('Report 결과 ZIP인지 확인하세요.')
        REPORT_FOLDER = str(manifests[0].parent)
    exp.check_report(REPORT_FOLDER)
    print('사용할 Report:', REPORT_FOLDER)
else:
    print('현재 모드에서는 Report 복원이 필요하지 않습니다.')
if MODE == 'forecast_only' and ROBUSTNESS_FOLDER is None:
    print('robustness 결과 ZIP을 선택하세요. 공식 예측만 계산하려면 취소하세요.')
    robust_upload = files.upload()
    if robust_upload:
        if len(robust_upload) != 1:
            raise ValueError('robustness ZIP 하나만 선택하세요.')
        restored_robust = Path('/content') / f'restored_robustness_{datetime.now():%Y%m%d_%H%M%S_%f}'
        unpack_zip(next(iter(robust_upload.values())), restored_robust)
        robust_manifests = [p for p in restored_robust.rglob('manifest.json') if 'raw_results' not in p.relative_to(restored_robust).parts]
        if len(robust_manifests) != 1:
            raise ValueError('robustness 결과 ZIP인지 확인하세요.')
        ROBUSTNESS_FOLDER = str(robust_manifests[0].parent)
""")
add("markdown", """## 6. 이 셀은 선택한 MODE로 실행합니다.

▶를 누르고 완료 문구가 나올 때까지 기다립니다. 종목/모델/조건별 진행 로그가 표시됩니다.
파일이 부족한 조건은 상태와 이유를 남깁니다. Test 결과로 모델을 다시 고르지 않습니다.

**Pilot 성공 후:** 2번 셀에서 MODE='report'로 변경하고 그 셀을 실행한 뒤 이 셀부터 다시 실행합니다.
**Forecast:** 최신 CSV를 4번에서 다시 업로드 → 2번에서 MODE='forecast_only' → 필요하면 5번 복원 → 이 셀.

예측 대상일 이전 자료만 사용하며 관련 종목의 과거 시점 연결 규칙을 유지합니다.
""")
add("code", """settings = exp.load_settings('config.json', mode=MODE, refit=REFIT)
torch.set_num_threads(2)
output_folder = Path('/content/results') / f'{MODE}_{datetime.now():%Y%m%d_%H%M%S_%f}'
if MODE == 'pilot':
    result = exp.run_pilot(DATA_FOLDER, settings, output_folder, 'config.json')
elif MODE == 'report':
    result = exp.run_report(DATA_FOLDER, settings, output_folder, 'config.json')
    REPORT_FOLDER = str(output_folder)
elif MODE == 'robustness':
    if REPORT_FOLDER is None:
        raise ValueError('5번 셀에서 Report를 복원하세요.')
    result = exp.run_robustness(REPORT_FOLDER, DATA_FOLDER, settings, output_folder, 'config.json')
    ROBUSTNESS_FOLDER = str(output_folder)
else:
    if REPORT_FOLDER is None:
        raise ValueError('5번 셀에서 Report를 복원하세요.')
    result = exp.run_forecast(REPORT_FOLDER, DATA_FOLDER, settings, output_folder, ROBUSTNESS_FOLDER)
print('실행 종료:', output_folder)
print('다음 Forecast에 사용할 REPORT_FOLDER:', REPORT_FOLDER)
notes = 'observations_robustness.md' if MODE == 'robustness' else 'observations.md'
display(Markdown((output_folder / notes).read_text(encoding='utf-8')))
""")
add("markdown", """## 7. 이 셀은 비교표와 최종 예측 상태를 보여 줍니다.

MAE(평균 절대오차)는 작을수록 좋습니다. 평균은 3개 seed(초기화 번호)의 결과이며 표준편차는 그 차이입니다.
동일 조건 비교와 모델별 최적 설정 비교는 다릅니다. 자세한 수치는 다운로드한 CSV에서 확인하세요.
Report의 예측가격 빈칸은 정상입니다. Forecast 후 12개 후보와 3개 최종값의 status가 모두 ok인지 확인합니다.
data_check.csv의 원본 결측·OHLC 경고와 sample_coverage.csv의 조건별 사용/제외 샘플 수도 확인하세요.
selection 단계에서는 Test를 검사하지 않습니다. Test 수는 선택을 봉인한 뒤 평가한 조건의 test 단계에 기록됩니다.
학습이 성공해도 Validation 20개 이상·coverage 70% 이상을 모두 만족해야 선택 가능합니다.
feature_compare.csv의 selection_eligible과 selection_reason을 확인하세요. 공통 날짜 MAE는 참고용입니다.
""")
add("code", """table_folder = Path(REPORT_FOLDER) if MODE == 'forecast_only' else output_folder
display(Markdown('**data_check.csv: 원본 자료 점검**'))
display(pd.read_csv(output_folder / 'data_check.csv'))
coverage_path = output_folder / 'details' / 'sample_coverage.csv'
if coverage_path.exists():
    display(Markdown('**sample_coverage.csv: 조건별 사용 가능한 샘플**'))
    display(pd.read_csv(coverage_path))
tables = (['walkforward_scores', 'calibration_compare', 'ensemble_compare', 'robust_selected_models']
          if MODE == 'robustness' else ['selected_models', 'feature_compare', 'related_compare', 'lookback_compare', 'history_compare'])
for name in tables:
    display(Markdown(f'**{name}.csv**'))
    table = pd.read_csv(table_folder / f'{name}.csv')
    columns = [c for c in ['asset', 'model', 'stage', 'condition', 'features', 'related', 'lookback',
                           'history_years', 'MAE_mean', 'MAE_std', 'incremental_improvement_pct',
                           'selected_final', 'status', 'reason'] if c in table]
    display((table if MODE == 'robustness' else table[columns]).round(5))
if MODE == 'forecast_only':
    for name in ['final_predictions_1014', 'forecast_diagnostics_1014', 'forecast_comparison_1014']:
        display(Markdown(f'**{name}**'))
        display(pd.read_csv(output_folder / f'{name}.csv'))
""")
add("markdown", """## 8. 이 셀은 종목별 그래프를 보여 줍니다.

NVDA → GOLD → BTC 순서로 표시합니다. Report는 종목별 14종, robustness는 5종과 NVDA 추가 3종입니다.
PNG(이미지)와 SVG(확대해도 선명한 그림)가 모두 저장됩니다. 모든 학습 기록은 runs 폴더에 있습니다.
선형회귀는 반복 학습이 없어 loss(학습 오차) 곡선을 만들지 않습니다.
""")
add("code", """for asset in ['NVDA', 'GOLD', 'BTC']:
    display(Markdown(f'## {asset}'))
    for path in sorted((table_folder / 'figures' / asset).glob('*.png')):
        display(Markdown(f'**{path.stem}**'))
        display(Image(filename=str(path)))
""")
add("markdown", """## 9. 이 셀은 보고서용 그림·표를 저장합니다.

방금 실험했다면 그대로 실행합니다. 학습이나 예측을 다시 계산하지 않습니다.
완료된 ZIP만 있다면 **1 → 2 및 파일 저장 셀들 → 3 → 이 셀 → 10** 순서로 실행합니다.
이 경우 `ASSETS_FROM_SAVED_ZIPS=True`로 바꾸고 Report·Robustness·Forecast ZIP 중 보유한 파일을 함께 선택하세요.
전체 가격 그림도 필요하면 4번에서 Report 당시의 원본 CSV를 올립니다. 해시가 다르면 해당 그림은 생략합니다.

자료가 없는 그림은 manifest에 사유를 남기고 표의 미확인 숫자는 비웁니다.
`final_selected_prediction`은 기존 공식 Forecast 값을 복사하며 robust와 비교해서 다시 선택하지 않습니다.
같은 폴더에 재저장하지 않습니다. 이미 report_assets가 있으면 새 이름으로 저장합니다.
""")
add("code", """from report_assets import generate_report_assets

GENERATE_REPORT_ASSETS = True
ASSETS_FROM_SAVED_ZIPS = False

if GENERATE_REPORT_ASSETS:
    asset_report = globals().get('REPORT_FOLDER')
    asset_robustness = globals().get('ROBUSTNESS_FOLDER')
    asset_forecast = None
    if ASSETS_FROM_SAVED_ZIPS:
        import json
        asset_report = asset_robustness = None
        restored_assets = Path('/content') / f'report_sources_{datetime.now():%Y%m%d_%H%M%S_%f}'
        saved_zips = files.upload()
        found = {}
        for index, (name, content) in enumerate(saved_zips.items()):
            if not name.lower().endswith('.zip'):
                raise ValueError('결과 ZIP만 선택하세요.')
            folder = restored_assets / str(index)
            unpack_zip(content, folder)
            manifests = [p for p in folder.rglob('manifest.json') if 'raw_results' not in p.relative_to(folder).parts]
            if len(manifests) != 1:
                raise ValueError(f'결과 폴더가 하나인 ZIP을 사용하세요: {name}')
            source = manifests[0].parent
            metadata = json.loads(manifests[0].read_text(encoding='utf-8-sig'))
            kind = ('robustness' if metadata.get('kind') == 'robustness' else
                    'report' if (source / 'selected_models.csv').is_file() else 'forecast')
            if kind in found:
                raise ValueError(f'{kind} ZIP은 하나만 선택하세요.')
            found[kind] = source
        asset_report, asset_robustness, asset_forecast = [found.get(k) for k in ('report', 'robustness', 'forecast')]
        output_folder = asset_forecast or asset_robustness or asset_report
    else:
        if 'output_folder' not in globals():
            raise ValueError('실행 결과가 없으면 ASSETS_FROM_SAVED_ZIPS=True로 바꾸세요.')
        if MODE in ('pilot', 'report'):
            asset_report, asset_robustness = output_folder, None
        elif MODE == 'forecast_only':
            asset_forecast = output_folder
    if output_folder is None:
        raise ValueError('읽을 결과 ZIP이 없습니다.')
    asset_destination = Path(output_folder) / 'report_assets'
    if asset_destination.exists():
        asset_destination = Path(output_folder) / f'report_assets_{datetime.now():%Y%m%d_%H%M%S_%f}'
    report_assets_folder = generate_report_assets(
        report_folder=asset_report, robustness_folder=asset_robustness, forecast_folder=asset_forecast,
        output_folder=asset_destination, data_folder=globals().get('DATA_FOLDER'))
    display(pd.read_csv(report_assets_folder / 'manifest/report_asset_manifest.csv'))
""")
add("markdown", """## 10. 이 셀은 결과 ZIP을 다운로드합니다.

▶를 누르고 다운로드를 허용하세요. **Report가 끝나면 Forecast 전에 Report ZIP부터 저장하세요.**
Colab 세션이 끝나면 파일이 사라질 수 있습니다. 실행 출력이 포함된 노트북도 파일 메뉴에서 저장하세요.

최종 확인: final_predictions_1014.csv(선택3개), all_predictions_1014.csv(후보12개),
selected_models.csv(선택 근거), model_scores.csv(성적), 비교CSV, figures(그림), observations.md(숫자 요약).
보고서는 직접 작성합니다. report_draft.md는 생성하지 않습니다.
과제의3종목/총4개 최종값 문구는 담당자에게 확인해야 합니다.
""")
add("code", """archive = shutil.make_archive(str(output_folder), 'zip', output_folder)
files.download(archive)
print('ZIP 저장 완료. Report ZIP과 Forecast ZIP을 모두 보관하세요.')
""")

notebook = {"nbformat": 4, "nbformat_minor": 5, "metadata": {
    "kernelspec": {"display_name": "Python 3", "language": "python", "name": "python3"},
    "language_info": {"name": "python", "version": "3.12"},
    "colab": {"name": "금융시계열_비교실험_Colab.ipynb", "provenance": []}}, "cells": cells}
target = ROOT / "금융시계열_비교실험_Colab.ipynb"
target.write_text(json.dumps(notebook, ensure_ascii=False, indent=1), encoding="utf-8")
print(f"Built {len(cells)} cells: {target.name}")
