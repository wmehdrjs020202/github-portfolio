import argparse, pathlib, json, csv, hashlib, time, re, html, platform
import numpy as np
import cv2
from PIL import Image, ImageDraw

def iou(a,b):
    left=max(a[0],b[0]);top=max(a[1],b[1]);right=min(a[2],b[2]);bottom=min(a[3],b[3])
    inter=max(0,right-left)*max(0,bottom-top)
    area=lambda x:max(0,x[2]-x[0])*max(0,x[3]-x[1])
    union=area(a)+area(b)-inter
    return inter/union if union>0 else 0.

def match(preds,gts,threshold=0.):
    used=set();rows=[]
    for p in sorted((x for x in preds if x['score']>=threshold),key=lambda x:-x['score']):
        candidates=[(iou(p['box'],g['box']),j) for j,g in enumerate(gts) if g['image']==p['image'] and g['class_id']==p['class_id'] and j not in used]
        best=max(candidates,default=(0,-1))
        ok=best[0]>=0.5
        if ok:used.add(best[1])
        rows.append({**p,'tp':int(ok),'fp':int(not ok),'matched_iou':best[0],'gt_index':best[1] if ok else None})
    return rows,used

def metrics(preds,gts,names):
    classes=[]
    for c,name in enumerate(names):
        gs=[g for g in gts if g['class_id']==c];ps=[p for p in preds if p['class_id']==c]
        rows,_=match(ps,gs)
        tp=np.cumsum([r['tp'] for r in rows]);fp=np.cumsum([r['fp'] for r in rows])
        recall=tp/len(gs) if gs else np.array([]);precision=tp/np.maximum(tp+fp,1)
        ap=float(np.mean([max(precision[recall>=r],default=0.) for r in np.linspace(0,1,101)])) if gs else None
        op,used=match(ps,gs,.25);ntp=sum(r['tp'] for r in op);nfp=len(op)-ntp;nfn=len(gs)-ntp
        classes.append(dict(class_id=c,name=name,gt=len(gs),TP=ntp,FP=nfp,FN=nfn,precision=ntp/(ntp+nfp) if ntp+nfp else 0.,recall=ntp/len(gs) if gs else 0.,AP50_101point=ap))
    tp=sum(c['TP'] for c in classes);fp=sum(c['FP'] for c in classes);fn=sum(c['FN'] for c in classes)
    p=tp/(tp+fp) if tp+fp else 0.;r=tp/(tp+fn) if tp+fn else 0.
    return dict(TP=tp,FP=fp,FN=fn,precision=p,recall=r,F1=2*p*r/(p+r) if p+r else 0.,mAP50_101point=float(np.mean([c['AP50_101point'] for c in classes if c['gt']]))),classes

def validate_evaluator():
    gt=[dict(image='x',class_id=0,box=[0,0,10,10]),dict(image='x',class_id=1,box=[0,0,10,10])]
    preds=[dict(image='x',class_id=0,box=[0,0,10,10],score=.9),dict(image='x',class_id=0,box=[0,0,10,10],score=.8),dict(image='x',class_id=1,box=[0,0,10,10],score=.7)]
    m,c=metrics(preds,gt,['a','b']);assert m['TP']==2 and m['FP']==1 and m['FN']==0 and abs(m['mAP50_101point']-1)<1e-10
    m,_=metrics([],gt,['a','b']);assert m['recall']==0 and m['mAP50_101point']==0
    assert abs(iou([0,0,10,10],[0,0,5,10])-.5)<1e-10
    assert iou([0,0,1,1],[2,2,3,3])==0
    # One detected object out of two: 51 of the 101 recall thresholds supported.
    gt2=[dict(image='x',class_id=0,box=[0,0,10,10]),dict(image='y',class_id=0,box=[0,0,10,10])]
    m,_=metrics(preds[:1],gt2,['a']);assert abs(m['mAP50_101point']-51/101)<1e-10

def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def save_csv(path,rows):
    with path.open('w',encoding='utf-8-sig',newline='') as f:
        w=csv.DictWriter(f,fieldnames=list(rows[0]));w.writeheader();w.writerows(rows)

def main():
    parser = argparse.ArgumentParser(description="Evaluate the original PCB training/test split with OpenCV DNN.")
    parser.add_argument("--model-dir", type=pathlib.Path, default=pathlib.Path(__file__).resolve().parents[1] / "src/kdg")
    parser.add_argument("--output", type=pathlib.Path, default=pathlib.Path("evaluation-results"))
    args = parser.parse_args()
    MODEL = args.model_dir
    OUT = args.output
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "검출결과_이미지").mkdir(exist_ok=True)
    (OUT / "raw_outputs").mkdir(exist_ok=True)
    validate_evaluator()
    names=(MODEL/'data/obj.names').read_text().splitlines()
    test=(MODEL/'data/test.txt').read_text().split();train=(MODEL/'data/train.txt').read_text().split()
    assert len(test)==15 and len(train)==58 and not set(test)&set(train)
    duplicates=set(sha(MODEL/f) for f in test)&set(sha(MODEL/f) for f in train)
    assert not duplicates,'Identical image bytes across training and test'
    gts=[];images=[];manifest=[]
    for rel in test:
        path=MODEL/rel;image=np.array(Image.open(path).convert('RGB'));h,w=image.shape[:2]
        label=path.with_suffix('.txt')
        for line in label.read_text().splitlines():
            if not line.strip():continue
            values=line.split();cid=int(values[0]);x,y,bw,bh=map(float,values[1:]);assert 0<=cid<len(names)
            assert all(0<=v<=1 for v in [x,y,bw,bh]) and bw>0 and bh>0
            gts.append(dict(image=path.name,class_id=cid,box=[(x-bw/2)*w,(y-bh/2)*h,(x+bw/2)*w,(y+bh/2)*h]))
        images.append((path,image));manifest.append(dict(image=path.name,width=w,height=h,image_sha256=sha(path),label_sha256=sha(label)))
    assert len(gts)==135
    cfg=(MODEL/'yolo-obj.cfg').read_text()
    # OpenCV RegionLayer otherwise discards scores below 0.2 and applies layer NMS.
    # Keep all scores down to .001 for AP and apply one explicit class-aware NMS.
    cfg=re.sub(r'\[yolo\]', '[yolo]\nthresh=0.001\nnms_threshold=0',cfg)
    cfgpath=OUT/'evaluation_only.cfg';cfgpath.write_text(cfg)
    cv2.setNumThreads(4)
    net=cv2.dnn.readNetFromDarknet(np.frombuffer(cfg.encode(),dtype=np.uint8),np.frombuffer((MODEL/'backup/yolo-obj_final.weights').read_bytes(),dtype=np.uint8))
    net.setPreferableBackend(cv2.dnn.DNN_BACKEND_OPENCV);net.setPreferableTarget(cv2.dnn.DNN_TARGET_CPU)
    predictions=[];timings=[]
    for i,(path,rgb) in enumerate(images):
        h,w=rgb.shape[:2];bgr=cv2.cvtColor(rgb,cv2.COLOR_RGB2BGR)
        blob=cv2.dnn.blobFromImage(bgr,1/255.,(416,416),swapRB=True,crop=False)
        net.setInput(blob);start=time.perf_counter();outputs=net.forward(net.getUnconnectedOutLayersNames());timings.append(time.perf_counter()-start)
        np.savez_compressed(OUT/'raw_outputs'/f'{path.stem}.npz',**{f'head_{k}':v for k,v in enumerate(outputs)})
        rows=np.concatenate(outputs,axis=0);assert rows.shape[1]==14 and np.isfinite(rows).all()
        # OpenCV Darknet Region outputs already contain objectness * class probability.
        # Decode one candidate per class (not just argmax), then class-aware NMS.
        for c in range(9):
            chosen=rows[rows[:,5+c]>=.001];boxes=[];scores=[]
            for row in chosen:
                x,y,bw,bh=row[:4]*np.array([w,h,w,h]);boxes.append([float(x-bw/2),float(y-bh/2),float(bw),float(bh)]);scores.append(float(row[5+c]))
            keep=cv2.dnn.NMSBoxes(boxes,scores,.001,.45) if boxes else []
            for idx in np.array(keep).reshape(-1):
                x,y,bw,bh=boxes[int(idx)];predictions.append(dict(image=path.name,class_id=c,score=scores[int(idx)],box=[x,y,x+bw,y+bh]))
        print(f'{i+1}/15 {path.name}: {sum(p["image"]==path.name and p["score"]>=.25 for p in predictions)} detections',flush=True)
    overall,classes=metrics(predictions,gts,names)
    matched,used=match(predictions,gts,.25);perimage=[]
    for path,rgb in images:
        gt=[g for g in gts if g['image']==path.name];pr=[p for p in matched if p['image']==path.name]
        tp=sum(p['tp'] for p in pr);perimage.append(dict(image=path.name,GT=len(gt),detections=len(pr),TP=tp,FP=len(pr)-tp,FN=len(gt)-tp))
        original=Image.fromarray(rgb);original.thumbnail((960,540));scale=original.width/rgb.shape[1]
        canvas=Image.new('RGB',(original.width*2,original.height+32),'white');canvas.paste(original,(0,32));canvas.paste(original,(original.width,32));draw=ImageDraw.Draw(canvas)
        draw.text((10,8),'Ground truth (blue)',fill='black');draw.text((original.width+10,8),'Predictions: TP green / FP red (score >= 0.25)',fill='black')
        for g in gt:
            box=[v*scale for v in g['box']];box[1]+=32;box[3]+=32;draw.rectangle(box,outline='blue',width=2);draw.text((box[0],max(32,box[1]-12)),names[g['class_id']],fill='blue')
        for p in pr:
            box=[v*scale for v in p['box']];box[0]+=original.width;box[2]+=original.width;box[1]+=32;box[3]+=32;color='green' if p['tp'] else 'red';draw.rectangle(box,outline=color,width=2);draw.text((box[0],max(32,box[1]-12)),f'{names[p["class_id"]]} {p["score"]:.3f}',fill=color)
        canvas.save(OUT/'검출결과_이미지'/f'{path.stem}.jpg',quality=92)
    report=dict(evaluation_date='2026-11-01',test_images=15,test_objects=135,train_images=58,overall=overall,per_class=classes,per_image=perimage,
        settings=dict(backend='OpenCV DNN CPU',opencv=cv2.__version__,numpy=np.__version__,input='416x416 direct resize; BGR to RGB; /255',class_score='OpenCV Region output already includes objectness; no second multiplication',AP_score_floor=.001,NMS_IoU=.45,NMS='class-aware; multi-label candidates',TP_IoU=.5,PR_confidence=.25,AP='101-point interpolated precision on recall 0:0.01:1, IoU=.5; mean over 9 classes',box_clipping=False,threads=4),
        weights_sha256=sha(MODEL/'backup/yolo-obj_final.weights'),original_cfg_sha256=sha(MODEL/'yolo-obj.cfg'),evaluation_cfg_sha256=sha(cfgpath),manifest=manifest,evaluator_self_checks='passed',exact_train_test_duplicate_images=0,
        scope='New offline evaluation of saved model; not historical recorded accuracy and not exact original MFC inference path. No retraining, no threshold tuning to test results.',
        limitations=['15 frames from same capture session; independence and new-board generalization not established.','Test label quality was not independently audited.','No webcam or GPU FPS measured.','Class-aware NMS and correct OpenCV score interpretation differ from existing MFC implementation.','Initial training weights/command provenance remains unconfirmed.'],
        sources=['https://raw.githubusercontent.com/opencv/opencv/4.12.0/modules/dnn/src/layers/region_layer.cpp','https://raw.githubusercontent.com/cocodataset/cocoapi/master/PythonAPI/pycocotools/cocoeval.py'])
    (OUT/'평가결과.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
    (OUT/'전체예측.json').write_text(json.dumps(dict(predictions=predictions,ground_truth=gts,matched_at_025=matched),ensure_ascii=False,indent=2),encoding='utf-8')
    save_csv(OUT/'클래스별_평가.csv',classes);save_csv(OUT/'이미지별_평가.csv',perimage)
    pct=lambda x:f'{100*x:.2f}%'
    lines=['# 저장된 YOLO 모델 추가 정량평가','',f'평가일: 2026-11-01 / 평가 이미지 15장 / 정답 객체 135개 / 9개 클래스','',f'- Precision: **{pct(overall["precision"])}**',f'- Recall: **{pct(overall["recall"])}**',f'- mAP@0.5 (101-point): **{pct(overall["mAP50_101point"])}**',f'- TP {overall["TP"]}개 / FP {overall["FP"]}개 / FN {overall["FN"]}개','',
    '## 평가 조건','- 저장된 final.weights 사용, 재학습 없음. OpenCV 4.12.0 DNN CPU.','- 입력 416×416 직접 리사이즈, RGB, 픽셀 /255.','- Precision·Recall: 점수 ≥0.25, 동일 클래스·IoU ≥0.5, 정답당 일대일 매칭. 전체 객체 기준 micro 평균.','- AP: 점수 ≥0.001 후보, 클래스별 NMS IoU 0.45 후 점수 순 정렬. 101개 recall 지점의 보간 precision 평균. 9개 클래스의 AP 평균을 mAP@0.5로 보고.','- OpenCV Darknet 출력의 클래스 점수에는 Objectness가 이미 반영되므로 다시 곱하지 않음.','- AP 계산을 위해 평가용 cfg에 thresh=0.001, nms_threshold=0 추가. 원본 cfg 및 가중치는 그대로 유지.','',
    '## 해석과 한계','- 예전에 기록된 정확도가 아니라, 기존 학습 모델을 현재 추가 평가한 결과입니다.','- 기존 MFC의 추가 Objectness 곱셈·전체 클래스 일괄 NMS와 다른 평가 경로입니다. 기존 앱의 성능으로 동일시하지 않습니다.','- 15장은 같은 촬영 세션에서 나온 이미지입니다. 파일명 중복·동일 파일 바이트 중복은 학습/평가 사이에 없지만 유사 프레임으로 인한 상관은 남습니다.','- 새로운 보드·조명·배경·결함에 대한 일반화는 검증하지 않았습니다.','- 별도 사람에 의한 라벨 정확도 검수는 수행하지 않았습니다.','- 이번 CPU 오프라인 평가의 처리 시간을 당시 웹캠/GPU FPS와 비교하지 않습니다.','',
    '## 클래스별 결과','|클래스|정답|TP|FP|FN|Precision|Recall|AP@0.5|','|---|---:|---:|---:|---:|---:|---:|---:|']
    for c in classes:lines.append('|'+ '|'.join(map(str,[c['name'],c['gt'],c['TP'],c['FP'],c['FN'],pct(c['precision']),pct(c['recall']),pct(c['AP50_101point'])]))+'|')
    lines+=['','## 파일','- 평가결과.json: 조건·수치·원본 해시·평가 이미지 목록','- 전체예측.json: 예측 박스·점수·정답·매칭 결과','- 클래스별_평가.csv / 이미지별_평가.csv','- 검출결과_이미지: 정답(파랑)과 예측(TP 초록·FP 빨강) 비교','- raw_outputs: 이미지별 모델 출력 원본','- evaluate.py: 포트폴리오 evaluation 폴더의 평가 코드','', '## 출처']+['- '+s for s in report['sources']]
    (OUT/'평가결과_설명.md').write_text('\n'.join(lines),encoding='utf-8-sig')
    rows=''.join('<tr>'+''.join('<td>'+html.escape(str(v))+'</td>' for v in [c['name'],c['gt'],c['TP'],c['FP'],c['FN'],pct(c['precision']),pct(c['recall']),pct(c['AP50_101point'])])+'</tr>' for c in classes)
    cards=''.join(f'<figure><figcaption>{html.escape(r["image"])} — TP {r["TP"]}, FP {r["FP"]}, FN {r["FN"]}</figcaption><img loading="lazy" src="검출결과_이미지/{pathlib.Path(r["image"]).stem}.jpg"></figure>' for r in perimage)
    page=f'''<!doctype html><html lang="ko"><meta charset="utf-8"><title>YOLO 추가 정량평가</title><style>body{{font-family:Arial,sans-serif;max-width:1200px;margin:40px auto;padding:0 24px;color:#222;line-height:1.7}}table{{border-collapse:collapse;width:100%}}td,th{{border:1px solid #ccc;padding:8px;text-align:right}}td:first-child{{text-align:left}}img{{width:100%}}figure{{margin:36px 0}}.results{{font-size:24px;font-weight:bold}}</style><h1>저장된 YOLO 모델 추가 정량평가</h1><p>2026-11-01 · 평가 15장 · 정답 135개 · 9개 클래스</p><p class="results">Precision {pct(overall['precision'])} · Recall {pct(overall['recall'])} · mAP@0.5 {pct(overall['mAP50_101point'])}</p><p>TP {overall['TP']} / FP {overall['FP']} / FN {overall['FN']}</p><p>OpenCV DNN CPU, 416×416 직접 리사이즈. P/R 점수 ≥0.25, IoU ≥0.5. AP는 점수 ≥0.001·클래스별 NMS 0.45·101-point 보간.</p><p><strong>기존 모델의 현재 추가 평가 결과이며, 당시 앱 성능이나 새로운 보드의 성능을 보장하지 않습니다.</strong> 같은 촬영 세션의 소규모 데이터입니다. 이번 평가에서는 OpenCV 점수 해석과 클래스별 NMS를 사용했습니다. 세부 조건은 <a href="평가결과_설명.md">설명</a>을 확인하세요.</p><table><tr><th>클래스</th><th>GT</th><th>TP</th><th>FP</th><th>FN</th><th>Precision</th><th>Recall</th><th>AP@0.5</th></tr>{rows}</table><h2>이미지별 정답·검출 비교</h2><p>왼쪽 정답(파랑) / 오른쪽 예측(TP 초록, FP 빨강)</p>{cards}</html>'''
    (OUT/'평가결과_보기.html').write_text(page,encoding='utf-8')
    print(json.dumps(overall,ensure_ascii=False),flush=True)
    print(json.dumps(classes,ensure_ascii=False),flush=True)
if __name__=='__main__':main()
