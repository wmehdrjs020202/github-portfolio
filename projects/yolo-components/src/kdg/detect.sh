
FILE=yolov3.weights
if [ -f "$FILE" ]; then
  echo "$FILE exist already"
else
  wget https://pjreddie.com/media/files/yolov3.weights
fi
darknet detector test cfg/coco.data cfg/yolov3.cfg yolov3.weights data/dog.jpg
echo "--------------------------------------------"
echo " xming 설치시 결과영상을 볼 수 있음."
echo " nomacs predictions.jpg"
echo "--------------------------------------------"

