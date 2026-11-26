# ============================================================
# KBO 연도별 우승팀 성적 데이터 분석 및 시각화
# 사용 패키지: numpy, pandas, matplotlib
# ============================================================

import numpy as np          # 수치 계산 라이브러리
import pandas as pd         # 데이터 조작 라이브러리
import matplotlib.pyplot as plt  # 시각화 라이브러리
import matplotlib.font_manager as fm  # 한글 폰트 설정용

# ============================================================
# [한글 폰트 설정]
# matplotlib 기본 설정은 한글을 지원하지 않아 깨질 수 있음
# Windows 환경에서는 'Malgun Gothic', macOS는 'AppleGothic' 사용
# ============================================================
import platform

if platform.system() == 'Windows':
    plt.rcParams['font.family'] = 'Malgun Gothic'   # 윈도우: 맑은 고딕
elif platform.system() == 'Darwin':
    plt.rcParams['font.family'] = 'AppleGothic'     # macOS: 애플 고딕
else:
    # Linux 계열: 나눔고딕이 설치되어 있을 경우
    plt.rcParams['font.family'] = 'NanumGothic'

plt.rcParams['axes.unicode_minus'] = False  # 음수 기호(-) 깨짐 방지


# ============================================================
# [데이터 준비]
# KBO 연도별 우승팀 성적 데이터를 딕셔너리 형태로 정의
# 2025년 득점/실점은 시즌 진행 중으로 임시값(추정치) 사용
# ============================================================
data = {
    '연도':  [2015, 2016, 2017, 2018, 2019, 2020, 2021, 2022, 2023, 2024, 2025],
    '우승팀': ['두산', '두산', 'KIA', '두산', '두산', 'NC', 'KT', 'SSG', 'LG', 'KIA', 'LG'],
    '승':    [79, 93, 87, 93, 88, 83, 76, 88, 86, 87, 85],
    '패':    [65, 50, 56, 51, 55, 55, 59, 52, 56, 55, 56],
    '무':    [0, 1, 1, 0, 1, 6, 9, 4, 2, 2, 3],
    '승률':  [0.549, 0.650, 0.608, 0.646, 0.615, 0.601, 0.563, 0.629, 0.606, 0.613, 0.603],
    '득점':  [807, 857, 837, 944, 786, 888, 711, 720, 767, 808, 790],  # 2025: 추정치
    '실점':  [748, 620, 636, 756, 648, 744, 635, 615, 674, 700, 710],  # 2025: 추정치
}
# 주의: 2025년 득점(790), 실점(710)은 시즌 종료 전 임시값(추정치)입니다.

# pandas DataFrame 으로 변환
df = pd.DataFrame(data)

print("=" * 50)
print("▶ 원본 데이터")
print("=" * 50)
print(df.to_string(index=False))  # index 없이 출력


# ============================================================
# [데이터 조작 1] 새로운 열 추가: 득실차 (득점 - 실점)
# numpy 를 이용해 두 열의 차이를 계산
# ============================================================
df['득실차'] = np.array(df['득점']) - np.array(df['실점'])
# 또는 pandas 만으로: df['득실차'] = df['득점'] - df['실점']

print("\n" + "=" * 50)
print("▶ [데이터 조작 1] 득실차 열 추가 결과")
print("=" * 50)
print(df[['연도', '우승팀', '득점', '실점', '득실차']].to_string(index=False))


# ============================================================
# [데이터 조작 2] 조건 필터링: 승률 0.620 이상인 시즌만 추출
# ============================================================
high_winrate = df[df['승률'] >= 0.620]

print("\n" + "=" * 50)
print("▶ [데이터 조작 2] 승률 0.620 이상인 시즌")
print("=" * 50)
print(high_winrate[['연도', '우승팀', '승률']].to_string(index=False))


# ============================================================
# [데이터 조작 3] 정렬: 승률 높은 순서로 내림차순 정렬
# ============================================================
sorted_df = df.sort_values(by='승률', ascending=False)

print("\n" + "=" * 50)
print("▶ [데이터 조작 3] 승률 높은 순 정렬")
print("=" * 50)
print(sorted_df[['연도', '우승팀', '승률']].to_string(index=False))


# ============================================================
# [데이터 조작 4] 팀별 우승 횟수 집계
# value_counts() 로 각 팀이 몇 번 등장했는지 셈
# ============================================================
win_counts = df['우승팀'].value_counts()

print("\n" + "=" * 50)
print("▶ [데이터 조작 4] 팀별 우승 횟수")
print("=" * 50)
print(win_counts)


# ============================================================
# [데이터 조작 5] numpy 를 이용한 평균 계산
# 전체 시즌의 평균 승률, 평균 득점, 평균 실점 출력
# ============================================================
avg_winrate = np.mean(df['승률'])  # numpy mean 함수
avg_score   = np.mean(df['득점'])
avg_against = np.mean(df['실점'])

print("\n" + "=" * 50)
print("▶ [데이터 조작 5] 전체 평균 통계 (numpy 계산)")
print("=" * 50)
print(f"  평균 승률: {avg_winrate:.3f}")
print(f"  평균 득점: {avg_score:.1f}점")
print(f"  평균 실점: {avg_against:.1f}점")


# ============================================================
# 시각화 준비: 2×2 격자 레이아웃으로 4개 그래프를 한 번에 그림
# figsize=(16, 12) → 가로 16인치, 세로 12인치 크기
# ============================================================
fig, axes = plt.subplots(2, 2, figsize=(16, 12))
fig.suptitle('KBO 연도별 우승팀 성적 분석 (2015–2025)', fontsize=18, fontweight='bold', y=0.98)


# ============================================================
# [시각화 1] 연도별 승률 변화 선그래프
# ============================================================
ax1 = axes[0, 0]  # 왼쪽 위 칸
ax1.plot(df['연도'], df['승률'],
         marker='o',       # 각 데이터 점에 원 표시
         color='steelblue',
         linewidth=2,
         markersize=7,
         label='승률')

# 각 점 위에 승률 값 표시
for x, y, team in zip(df['연도'], df['승률'], df['우승팀']):
    ax1.annotate(f'{y:.3f}\n({team})',
                 xy=(x, y),
                 xytext=(0, 8),       # 텍스트 위치를 점 위로 8픽셀 이동
                 textcoords='offset points',
                 ha='center',
                 fontsize=7.5)

# 평균 승률 수평선 추가
ax1.axhline(y=avg_winrate, color='red', linestyle='--', linewidth=1.2, label=f'평균 승률 ({avg_winrate:.3f})')

ax1.set_title('연도별 우승팀 승률 변화', fontsize=13, fontweight='bold')
ax1.set_xlabel('연도')
ax1.set_ylabel('승률')
ax1.set_xticks(df['연도'])           # x축 눈금을 연도로 설정
ax1.set_xticklabels(df['연도'], rotation=45)
ax1.set_ylim(0.52, 0.68)            # y축 범위 설정
ax1.legend(fontsize=9)
ax1.grid(axis='y', linestyle='--', alpha=0.5)  # 수평 격자선


# ============================================================
# [시각화 2] 팀별 우승 횟수 막대그래프
# ============================================================
ax2 = axes[0, 1]  # 오른쪽 위 칸

# 우승 횟수를 내림차순으로 정렬
win_counts_sorted = win_counts.sort_values(ascending=False)
colors = ['#E74C3C', '#3498DB', '#2ECC71', '#F39C12', '#9B59B6']  # 팀마다 다른 색상

bars = ax2.bar(win_counts_sorted.index,   # x: 팀 이름
               win_counts_sorted.values,  # y: 우승 횟수
               color=colors[:len(win_counts_sorted)],
               edgecolor='black',
               linewidth=0.8)

# 막대 위에 숫자 표시
for bar in bars:
    height = bar.get_height()
    ax2.text(bar.get_x() + bar.get_width() / 2,  # 막대 가운데 x 위치
             height + 0.05,                        # 막대 위로 약간 이동
             f'{int(height)}회',
             ha='center', va='bottom', fontsize=11, fontweight='bold')

ax2.set_title('팀별 KBO 우승 횟수 (2015–2025)', fontsize=13, fontweight='bold')
ax2.set_xlabel('팀')
ax2.set_ylabel('우승 횟수 (회)')
ax2.set_ylim(0, win_counts_sorted.max() + 1)
ax2.grid(axis='y', linestyle='--', alpha=0.5)


# ============================================================
# [시각화 3] 연도별 득점 vs 실점 비교 막대그래프
# ============================================================
ax3 = axes[1, 0]  # 왼쪽 아래 칸

x = np.arange(len(df['연도']))  # x 위치 배열 [0, 1, 2, ..., 10]
width = 0.35                     # 막대 너비

bars1 = ax3.bar(x - width / 2, df['득점'], width,
                label='득점', color='#3498DB', edgecolor='black', linewidth=0.5)
bars2 = ax3.bar(x + width / 2, df['실점'], width,
                label='실점', color='#E74C3C', edgecolor='black', linewidth=0.5)

# x축 눈금을 연도로 설정
ax3.set_xticks(x)
ax3.set_xticklabels(df['연도'], rotation=45)

ax3.set_title('연도별 득점 vs 실점 비교', fontsize=13, fontweight='bold')
ax3.set_xlabel('연도')
ax3.set_ylabel('점수')
ax3.legend(fontsize=10)
ax3.grid(axis='y', linestyle='--', alpha=0.5)

# 2025년 막대에 '임시값' 텍스트 표시
ax3.annotate('*임시값',
             xy=(x[-1], df['득점'].iloc[-1]),
             xytext=(x[-1] - 0.6, df['득점'].iloc[-1] + 20),
             fontsize=8, color='gray')


# ============================================================
# [시각화 4] 연도별 득실차 막대그래프 (양수: 파랑, 음수: 빨강)
# ============================================================
ax4 = axes[1, 1]  # 오른쪽 아래 칸

# 득실차 양수/음수에 따라 색상 다르게 지정
bar_colors = ['#3498DB' if v >= 0 else '#E74C3C' for v in df['득실차']]

ax4.bar(df['연도'], df['득실차'],
        color=bar_colors, edgecolor='black', linewidth=0.8)

# 0 기준선 표시
ax4.axhline(y=0, color='black', linewidth=1.2)

# 각 막대 위/아래에 득실차 값 표시
for year, val in zip(df['연도'], df['득실차']):
    offset = 3 if val >= 0 else -15
    ax4.text(year, val + offset, str(val),
             ha='center', va='bottom', fontsize=8)

ax4.set_title('연도별 우승팀 득실차 (득점 - 실점)', fontsize=13, fontweight='bold')
ax4.set_xlabel('연도')
ax4.set_ylabel('득실차 (점)')
ax4.set_xticks(df['연도'])
ax4.set_xticklabels(df['연도'], rotation=45)
ax4.grid(axis='y', linestyle='--', alpha=0.5)

# 범례 직접 추가
from matplotlib.patches import Patch
legend_elements = [Patch(facecolor='#3498DB', label='득점 > 실점'),
                   Patch(facecolor='#E74C3C', label='득점 < 실점')]
ax4.legend(handles=legend_elements, fontsize=9)


# ============================================================
# 레이아웃 자동 정렬 및 그래프 출력
# tight_layout 은 그래프끼리 겹치지 않도록 간격을 자동 조정
# ============================================================
plt.tight_layout(rect=[0, 0, 1, 0.96])  # suptitle 공간 확보
plt.show()  # 화면에 그래프 표시
