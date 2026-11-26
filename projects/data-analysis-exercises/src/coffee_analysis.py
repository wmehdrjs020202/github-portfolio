import numpy as np
import pandas as pd
import matplotlib.pyplot as plt

plt.rcParams['font.family'] = 'Malgun Gothic'
plt.rcParams['axes.unicode_minus'] = False

# 데이터 생성
data = {
    '브랜드': ['스타벅스', '메가커피', '이디야', '빽다방', '컴포즈커피', '더벤티'],
    '가격': [4700, 2000, 3200, 2000, 1800, 2000],
    '용량_ml': [355, 710, 532, 710, 591, 600],
    '카페인_mg': [150, 199.7, 158, 293, 156, 236]
}

# Pandas 데이터프레임(표)로 변환
df = pd.DataFrame(data)

# --------------------------------------------------
# 데이터 조작
# --------------------------------------------------

# 1. 각 브랜드 100ml 당 가격 계산
df['100ml당_가격'] = df['가격'] / df['용량_ml'] * 100

# 2. 각 브랜드 100ml 당 카페인 함량 계산
df['100ml당_카페인'] = df['카페인_mg'] / df['용량_ml'] * 100

# 3. 브랜드들 가격 낮은 순서대로 정렬
df_price_sorted = df.sort_values(by='가격')

# 4. 브랜드들 100ml 당 가격이 낮은 순서대로 정렬(가성비)
df_value_sorted = df.sort_values(by='100ml당_가격')

# 5. 카페인 함량이 200mg 이상인 브랜드만 추출
high_caffeine = df[df['카페인_mg'] >= 200]

# 6. 가격을 기준으로 브랜드를 저가 / 중가 / 고가로 분류
df['가격대'] = pd.cut(
    df['가격'],
    bins=[0, 2000, 3500, 5000],
    labels=['저가', '중가', '고가']
)

# 가격대별 평균 가격 계산
group_price = df.groupby('가격대', observed=False)['가격'].mean()

# --------------------------------------------------
# 데이터 조작 결과 출력
# --------------------------------------------------
print("\n[원본 데이터]")
print(df[['브랜드', '가격', '용량_ml', '카페인_mg']])

print("\n[1, 2번 조작 결과: 100ml당 가격 / 100ml당 카페인 추가]")
print(df[['브랜드', '가격', '용량_ml', '카페인_mg', '100ml당_가격', '100ml당_카페인']])

print("\n[3번 조작 결과: 가격 오름차순 정렬]")
print(df_price_sorted[['브랜드', '가격']])

print("\n[4번 조작 결과: 100ml당 가격 오름차순 정렬]")
print(df_value_sorted[['브랜드', '100ml당_가격']])

print("\n[5번 조작 결과: 카페인 200mg 이상 브랜드 추출]")
print(high_caffeine[['브랜드', '카페인_mg']])

print("\n[6번 조작 결과: 가격대 분류]")
print(df[['브랜드', '가격', '가격대']])

print("\n[가격대별 평균 가격]")
print(group_price)

# --------------------------------------------------
# NumPy 활용
# --------------------------------------------------
prices = np.array(df['가격'])
caffeine = np.array(df['카페인_mg'])

print("\n[NumPy 계산 결과]")
print("평균 가격:", np.mean(prices))
print("가격 표준편차:", np.std(prices))
print("카페인이 가장 높은 브랜드:", df.loc[np.argmax(caffeine), '브랜드'])

# -------------------------------
# Figure 1: 가격 막대그래프
# -------------------------------
plt.figure(figsize=(10, 6))
plt.bar(df['브랜드'], df['가격'])
plt.title('브랜드별 아메리카노 가격 비교')
plt.xlabel('브랜드')
plt.ylabel('가격(원)')
plt.xticks(rotation=30)
plt.tight_layout()

# -------------------------------
# Figure 2: 용량-가격 산점도
# -------------------------------
plt.figure(figsize=(10, 6))
plt.scatter(df['용량_ml'], df['가격'], s=100)

for i in range(len(df)):
    plt.text(df.loc[i, '용량_ml'] + 5, df.loc[i, '가격'] + 20, df.loc[i, '브랜드'])

plt.title('아메리카노 용량과 가격의 관계')
plt.xlabel('용량(ml)')
plt.ylabel('가격(원)')
plt.tight_layout()

# -------------------------------
# Figure 3: 가격 히스토그램
# -------------------------------
plt.figure(figsize=(10, 6))
plt.hist(df['가격'], bins=5)
plt.title('아메리카노 가격 분포')
plt.xlabel('가격(원)')
plt.ylabel('빈도수')
plt.tight_layout()

# -------------------------------
# Figure 4: 100ml당 가격 선그래프
# -------------------------------
df_value_line = df.sort_values(by='100ml당_가격')

plt.figure(figsize=(10, 6))
plt.plot(df_value_line['브랜드'], df_value_line['100ml당_가격'], marker='o')
plt.title('브랜드별 100ml당 가격 비교')
plt.xlabel('브랜드')
plt.ylabel('100ml당 가격(원)')
plt.xticks(rotation=30)
plt.tight_layout()

# 마지막에 한 번만 출력
plt.show()