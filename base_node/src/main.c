#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include "gnss_thread.h"
#include "tracking_thread.h"
#include "aircraft_tracking.h"

int main(void) {

    /**
     *  distance ≈ 300 m
        CPA invalid
        risk = DANGER
    */
    const char *json_danger_current =
    "{\"hex\":\"7c7d00\",\"callsign\":\"DANGNOW\",\"altitude\":1000,"
    "\"speed\":null,\"latitude\":-27.8513020,\"longitude\":153.3730000,\"track\":null}";

    /**
     * distance ≈ 1500 m
        CPA invalid
        risk = WARNING
    */
    const char *json_warning_current =
    "{\"hex\":\"7c7d01\",\"callsign\":\"WARNNOW\",\"altitude\":1000,"
    "\"speed\":null,\"latitude\":-27.8405102,\"longitude\":153.3730000,\"track\":null}";

    /**
    distance ≈ 3000 m
    CPA invalid/not approaching
    risk = SAFE
    */
    const char *json_safe_far_away =
    "{\"hex\":\"7c7d02\",\"callsign\":\"SAFEFAR\",\"altitude\":1000,"
    "\"speed\":100,\"latitude\":-27.8270204,\"longitude\":153.3730000,\"track\":0}";

    /**
    distance ≈ 1500 m
    CPA time ≈ 29 s
    CPA distance ≈ 0 m
    risk = DANGER
    */
    const char *json_danger_cpa =
    "{\"hex\":\"7c7d03\",\"callsign\":\"DANGCPA\",\"altitude\":1000,"
    "\"speed\":100,\"latitude\":-27.8405102,\"longitude\":153.3730000,\"track\":180}";


    /**
    current distance ≈ 3160 m
    CPA time ≈ 58 s
    CPA distance ≈ 1000 m
    risk = WARNING
    */
    const char *json_warning_cpa =
    "{\"hex\":\"7c7d04\",\"callsign\":\"WARNCPA\",\"altitude\":1000,"
    "\"speed\":100,\"latitude\":-27.8270204,\"longitude\":153.3831717,\"track\":180}";

    /**
     * distance ≈ 5000 m
        CPA distance ≈ 0 m
        CPA time ≈ 190 s
        risk = SAFE
    */
    const char *json_safe_cpa_too_late =
        "{\"hex\":\"7c7d05\",\"callsign\":\"LATEXCPA\",\"altitude\":1000,"
        "\"speed\":50,\"latitude\":-27.8090340,\"longitude\":153.3730000,\"track\":180}";

    /**
    position invalid
    geometry invalid
    CPA invalid
    risk = SAFE    
    */
    const char *json_safe_no_position =
        "{\"hex\":\"7c7d06\",\"callsign\":\"NOPOS2\",\"altitude\":1000,"
        "\"speed\":100,\"latitude\":null,\"longitude\":153.3730000,\"track\":180}";


    aircraft_tracking_init();
    while (1) {
        // if base is locked -> move to risk engine and aircraft tracking mode
        // if base is not locked -> wait for GNSS thread to lock base location
        
        printk("main alive\n");

        aircraft_tracking_submit_json(json_danger_current, strlen(json_danger_current));
        k_sleep(K_MSEC(100));

        aircraft_tracking_submit_json(json_warning_current, strlen(json_warning_current));
        k_sleep(K_MSEC(100));

        aircraft_tracking_submit_json(json_safe_far_away, strlen(json_safe_far_away));
        k_sleep(K_MSEC(100));

        aircraft_tracking_submit_json(json_danger_cpa, strlen(json_danger_cpa));
        k_sleep(K_MSEC(100));

        aircraft_tracking_submit_json(json_warning_cpa, strlen(json_warning_cpa));
        k_sleep(K_MSEC(100));

        aircraft_tracking_submit_json(json_safe_cpa_too_late, strlen(json_safe_cpa_too_late));
        k_sleep(K_MSEC(100));

        k_sleep(K_SECONDS(2));
    }

    return 0;
}