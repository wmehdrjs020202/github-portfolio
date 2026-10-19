#include "pch.h"
#include "ArduinoSerialController.h"

#include <cwchar>
#include <string>

namespace
{
	const wchar_t* const kMotorSerialPort = L"\\\\.\\COM4";
	const wchar_t* const kLedSerialPort = L"\\\\.\\COM3";
	const DWORD kMotorSerialBaudRate = CBR_115200;
	const DWORD kLedSerialBaudRate = CBR_9600;

	bool IsSameSerialTarget(const wchar_t* lhsPort, DWORD lhsBaudRate, const wchar_t* rhsPort, DWORD rhsBaudRate)
	{
		return lhsPort != nullptr &&
			rhsPort != nullptr &&
			lhsBaudRate == rhsBaudRate &&
			::wcscmp(lhsPort, rhsPort) == 0;
	}
}

CArduinoSerialController::CArduinoSerialController()
	: m_motorSerialHandle(INVALID_HANDLE_VALUE)
	, m_ledSerialHandle(INVALID_HANDLE_VALUE)
{
}

CArduinoSerialController::~CArduinoSerialController()
{
	Close();
}

bool CArduinoSerialController::SendMotorCommand(const char* commandText)
{
	return SendCommand(kMotorSerialPort, kMotorSerialBaudRate, commandText);
}

bool CArduinoSerialController::SendLedBrightness(int pwmValue)
{
	const int clampedValue = ClampPwm(pwmValue);
	const std::string command = "B" + std::to_string(clampedValue);
	return SendCommand(kLedSerialPort, kLedSerialBaudRate, command.c_str());
}

bool CArduinoSerialController::SendCommand(const wchar_t* portName, DWORD baudRate, const char* commandText)
{
	if (portName == nullptr || commandText == nullptr || commandText[0] == '\0')
	{
		return false;
	}

	HANDLE& serialHandle = SelectHandle(portName, baudRate);
	if (!EnsureOpen(serialHandle, portName, baudRate))
	{
		return false;
	}

	return WriteLine(serialHandle, commandText);
}

void CArduinoSerialController::Close()
{
	if (m_motorSerialHandle != INVALID_HANDLE_VALUE)
	{
		::CloseHandle(m_motorSerialHandle);
		m_motorSerialHandle = INVALID_HANDLE_VALUE;
	}

	if (m_ledSerialHandle != INVALID_HANDLE_VALUE)
	{
		::CloseHandle(m_ledSerialHandle);
		m_ledSerialHandle = INVALID_HANDLE_VALUE;
	}
}

int CArduinoSerialController::ClampPwm(int pwmValue)
{
	if (pwmValue < 0)
	{
		return 0;
	}
	if (pwmValue > 255)
	{
		return 255;
	}
	return pwmValue;
}

bool CArduinoSerialController::EnsureOpen(HANDLE& serialHandle, const wchar_t* portName, DWORD baudRate)
{
	if (serialHandle != INVALID_HANDLE_VALUE)
	{
		return true;
	}

	serialHandle = ::CreateFileW(
		portName,
		GENERIC_READ | GENERIC_WRITE,
		0,
		nullptr,
		OPEN_EXISTING,
		0,
		nullptr);
	if (serialHandle == INVALID_HANDLE_VALUE)
	{
		return false;
	}

	DCB dcb = {};
	dcb.DCBlength = sizeof(dcb);
	if (::GetCommState(serialHandle, &dcb))
	{
		dcb.BaudRate = baudRate;
		dcb.ByteSize = 8;
		dcb.Parity = NOPARITY;
		dcb.StopBits = ONESTOPBIT;
		::SetCommState(serialHandle, &dcb);
	}

	COMMTIMEOUTS timeouts = {};
	timeouts.WriteTotalTimeoutConstant = 100;
	::SetCommTimeouts(serialHandle, &timeouts);
	::PurgeComm(serialHandle, PURGE_RXCLEAR | PURGE_TXCLEAR);

	
	::Sleep(1800);
	return true;
}

bool CArduinoSerialController::WriteLine(HANDLE& serialHandle, const char* commandText)
{
	if (serialHandle == INVALID_HANDLE_VALUE || commandText == nullptr)
	{
		return false;
	}

	std::string payload = commandText;
	payload += "\n";

	DWORD writtenBytes = 0;
	const BOOL writeSucceeded = ::WriteFile(
		serialHandle,
		payload.data(),
		static_cast<DWORD>(payload.size()),
		&writtenBytes,
		nullptr);

	if (!writeSucceeded)
	{
		::CloseHandle(serialHandle);
		serialHandle = INVALID_HANDLE_VALUE;
		return false;
	}

	return writtenBytes == payload.size();
}

HANDLE& CArduinoSerialController::SelectHandle(const wchar_t* portName, DWORD baudRate)
{
	if (IsSameSerialTarget(portName, baudRate, kLedSerialPort, kLedSerialBaudRate))
	{
		return m_ledSerialHandle;
	}

	return m_motorSerialHandle;
}
