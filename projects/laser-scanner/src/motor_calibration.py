import time
import odrive
from odrive.enums import *

odrv0 = odrive.find_any()
odrv0.clear_errors()

odrv0.axis0.requested_state = AXIS_STATE_FULL_CALIBRATION_SEQUENCE

while odrv0.axis0.current_state != AXIS_STATE_IDLE:
    time.sleep(0.5)

print(hex(odrv0.axis0.error))
print(hex(odrv0.axis0.motor.error))
print(hex(odrv0.axis0.encoder.error))
print(hex(odrv0.axis0.controller.error))

if odrv0.axis0.error == 0:
    odrv0.axis0.motor.config.pre_calibrated = True
    odrv0.axis0.encoder.config.pre_calibrated = True
    odrv0.save_configuration()
    print("calibration saved")
else:
    print("calibration failed")