import sys
import time
import odrive
from odrive.enums import *

deg = float(sys.argv[1])
turns = (deg / 360.0)* 8.0

odrv0 = odrive.find_any()
odrv0.clear_errors()

odrv0.axis0.controller.config.control_mode = CONTROL_MODE_POSITION_CONTROL
odrv0.axis0.controller.config.input_mode = INPUT_MODE_POS_FILTER

if odrv0.axis0.current_state != AXIS_STATE_CLOSED_LOOP_CONTROL:
    odrv0.axis0.requested_state = AXIS_STATE_CLOSED_LOOP_CONTROL
    time.sleep(0.3)

odrv0.axis0.controller.input_pos = turns
print(f"move to {deg} deg = {odrv0.axis0.encoder.pos_estimate} turns")

