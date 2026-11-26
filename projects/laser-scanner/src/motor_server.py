import socket
#프로그램끼리 대화하는 통신 창구 프로그램 계속 실행 하고 명령만 전달
#sys는 전화 열고 끊기 반복
import odrive
from odrive.enums import *

odrv0 = odrive.find_any()

odrv0.axis0.controller.config.control_mode = CONTROL_MODE_POSITION_CONTROL
odrv0.axis0.controller.config.input_mode = INPUT_MODE_POS_FILTER
odrv0.axis0.requested_state = AXIS_STATE_CLOSED_LOOP_CONTROL
deg = 0.0

server = socket.socket()
#자기 컴퓨터 자신
server.bind(("127.0.0.1", 9999))
server.listen(1)

conn, addr = server.accept()

while True:
    data = conn.recv(1024).decode()
    
    deg = float(data)
    turns = (deg / 360.0) * 8.0

    odrv0.axis0.controller.input_pos = turns 

    print("move:", deg)