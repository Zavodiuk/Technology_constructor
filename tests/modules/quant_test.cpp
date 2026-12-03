#define main zvd_suite_unused_main
#include "13.11_zvd_master_integration_suite_v30.cpp"
#undef main
#include "13.11_zvd_quant_financial_arbiter_v30.hpp"

int main() {
    int r1 = zvd_quant_financial_evaluate("ZVD_FIN_HFT_AUDIT", 0, 1.0);
    int r2 = zvd_quant_financial_evaluate("ZVD_FIN_SIGNAL", 0, 1.2);
    return (r1 >= 0 && r2 >= 0) ? 0 : 1;
}
