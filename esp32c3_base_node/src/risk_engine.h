#ifndef RISK_ENGINE_H
#define RISK_ENGINE_H

void risk_engine_notify_table_update(void);

enum RiskLevel {
    RISK_LEVEL_SAFE,
    RISK_LEVEL_WARNING,
    RISK_LEVEL_DANGER
};

#endif