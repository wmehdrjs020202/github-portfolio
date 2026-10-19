function goCompare() {
    const checked = Array.from(document.querySelectorAll('input[name="compare_ids"]:checked'))
        .map((element) => element.value);

    if (checked.length !== 2) {
        alert("비교할 검사 결과 2개를 선택해 주세요.");
        return;
    }

    window.location.href = `/compare?left=${checked[0]}&right=${checked[1]}`;
}
