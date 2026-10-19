#pragma once

#include <windows.h>

class CArduinoSerialController
{
public:
	CArduinoSerialController();
	~CArduinoSerialController();

	bool SendMotorCommand(const char* commandText);
	bool SendLedBrightness(int pwmValue);
	bool SendCommand(const wchar_t* portName, DWORD baudRate, const char* commandText);
	void Close();

	static int ClampPwm(int pwmValue);

private:
	bool EnsureOpen(HANDLE& serialHandle, const wchar_t* portName, DWORD baudRate);
	bool WriteLine(HANDLE& serialHandle, const char* commandText);
	HANDLE& SelectHandle(const wchar_t* portName, DWORD baudRate);

	HANDLE m_motorSerialHandle;
	HANDLE m_ledSerialHandle;
};
