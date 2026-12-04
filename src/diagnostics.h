#pragma once
void diagnosticsInit(void);
void diagnosticsLog(const char *level, const char *message);
void diagnosticsCrash(const char *message);
