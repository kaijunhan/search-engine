#pragma once

enum class MainThreadSignal { None, Refill, Done, Empty };
enum class WorkerAction { Continue, Exit, ExitAndSignalDone };
enum class SenderAction { Wait, Send, Exit };