#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <process.h>
#include <time.h>

// ==================== HOSPITAL IPC USING PIPES (Windows) ====================

// Global mutex for console output
HANDLE console_mutex;

typedef struct {
    int monitor_id;
    int patient_id;
    int heart_rate;
    int blood_pressure_sys;
    int blood_pressure_dia;
    int oxygen_level;
    char timestamp[30];
} VitalSigns;

typedef struct {
    int alert_id;
    int monitor_id;
    int patient_id;
    char severity[20];
    char message[200];
    char timestamp[30];
} AlertMessage;

// Safe print function (thread-safe)
void safe_printf(const char *format, ...) {
    WaitForSingleObject(console_mutex, INFINITE);
    
    va_list args;
    va_start(args, format);
    vprintf(format, args);
    va_end(args);
    
    ReleaseMutex(console_mutex);
}

// Windows-compatible sleep function (milliseconds)
void sleep_ms(int ms) {
    Sleep(ms);
}

// Get current timestamp (Windows compatible)
void get_timestamp(char *buffer, size_t size) {
    time_t rawtime;
    struct tm *timeinfo;
    time(&rawtime);
    timeinfo = localtime(&rawtime);
    strftime(buffer, size, "%H:%M:%S", timeinfo);
}

// Windows high-resolution timing
double get_time_ms() {
    LARGE_INTEGER freq, count;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&count);
    return (double)count.QuadPart * 1000.0 / (double)freq.QuadPart;
}

// Generate random vital signs
VitalSigns generate_vitals(int monitor_id, int patient_id) {
    VitalSigns vs;
    vs.monitor_id = monitor_id;
    vs.patient_id = patient_id;
    vs.heart_rate = 60 + (rand() % 100);  // 60-160 bpm
    vs.blood_pressure_sys = 90 + (rand() % 60);  // 90-150 mmHg
    vs.blood_pressure_dia = 60 + (rand() % 40);  // 60-100 mmHg
    vs.oxygen_level = 85 + (rand() % 15);  // 85-100%
    get_timestamp(vs.timestamp, sizeof(vs.timestamp));
    return vs;
}

// Check if vitals are critical
int is_critical(VitalSigns *vs) {
    if (vs->heart_rate > 120 || vs->heart_rate < 50) return 1;
    if (vs->blood_pressure_sys > 140 || vs->blood_pressure_sys < 90) return 1;
    if (vs->oxygen_level < 92) return 1;
    return 0;
}

// Create alert from critical vitals
AlertMessage create_alert(VitalSigns *vs) {
    AlertMessage alert;
    alert.alert_id = rand() % 1000;
    alert.monitor_id = vs->monitor_id;
    alert.patient_id = vs->patient_id;
    strcpy(alert.timestamp, vs->timestamp);
    
    if (vs->heart_rate > 120) {
        strcpy(alert.severity, "CRITICAL");
        sprintf(alert.message, "TACHYCARDIA! Heart rate %d bpm", vs->heart_rate);
    } else if (vs->heart_rate < 50) {
        strcpy(alert.severity, "CRITICAL");
        sprintf(alert.message, "BRADYCARDIA! Heart rate %d bpm", vs->heart_rate);
    } else if (vs->oxygen_level < 92) {
        strcpy(alert.severity, "CRITICAL");
        sprintf(alert.message, "HYPOXIA! Oxygen level %d%%", vs->oxygen_level);
    } else if (vs->blood_pressure_sys > 140) {
        strcpy(alert.severity, "WARNING");
        sprintf(alert.message, "High BP: %d/%d mmHg", vs->blood_pressure_sys, vs->blood_pressure_dia);
    } else {
        strcpy(alert.severity, "INFO");
        sprintf(alert.message, "Vitals: HR=%d, BP=%d/%d, O2=%d%%", 
                vs->heart_rate, vs->blood_pressure_sys, vs->blood_pressure_dia, vs->oxygen_level);
    }
    
    return alert;
}

// ==================== PIPE STRUCTURE (Windows) ====================
typedef struct {
    HANDLE read_handle;
    HANDLE write_handle;
} PipeHandle;

// Create a pipe (Windows)
int create_pipe(PipeHandle *pipe) {
    SECURITY_ATTRIBUTES sa = {sizeof(SECURITY_ATTRIBUTES), NULL, TRUE};
    return CreatePipe(&pipe->read_handle, &pipe->write_handle, &sa, 0);
}

// Write to pipe (Windows)
int write_pipe(PipeHandle *pipe, void *data, int size) {
    DWORD bytes_written;
    return WriteFile(pipe->write_handle, data, size, &bytes_written, NULL);
}

// Read from pipe (Windows)
int read_pipe(PipeHandle *pipe, void *buffer, int size) {
    DWORD bytes_read;
    return ReadFile(pipe->read_handle, buffer, size, &bytes_read, NULL);
}

// Close pipe handles
void close_pipe(PipeHandle *pipe) {
    CloseHandle(pipe->read_handle);
    CloseHandle(pipe->write_handle);
}

// ==================== THREAD DATA ====================
typedef struct {
    int monitor_id;
    int patient_id;
    PipeHandle *write_pipe;
    int alert_count;
} MonitorThreadData;

typedef struct {
    PipeHandle *read_pipe;
    int num_monitors;
    int total_alerts;
    int critical_alerts;
    double start_time;
} NurseStationData;

// ==================== HEART MONITOR THREAD ====================
unsigned int __stdcall heart_monitor_thread(void *arg) {
    MonitorThreadData *data = (MonitorThreadData*)arg;
    
    safe_printf("[Monitor %d] Started monitoring Patient %d\n", data->monitor_id, data->patient_id);
    
    data->alert_count = 0;
    for (int i = 0; i < 8; i++) {  // Send 8 readings
        sleep_ms(1000);  // Monitor every second
        
        // Generate vital signs
        VitalSigns vs = generate_vitals(data->monitor_id, data->patient_id);
        
        // Get timestamp for start
        double start_ms = get_time_ms();
        safe_printf("[START] Monitor %d reading Patient %d at %.0f ms\n", 
               data->monitor_id, data->patient_id, start_ms);
        
        // Create alert
        AlertMessage alert = create_alert(&vs);
        
        // Send alert through pipe to nurse station
        write_pipe(data->write_pipe, &alert, sizeof(AlertMessage));
        
        if (is_critical(&vs)) {
            data->alert_count++;
        }
        
        double finish_ms = get_time_ms();
        safe_printf("[FINISH] Monitor %d finished Patient %d at %.0f ms\n", 
               data->monitor_id, data->patient_id, finish_ms);
    }
    
    safe_printf("[Monitor %d] Monitoring complete. Sent %d alerts\n", 
           data->monitor_id, data->alert_count);
    
    return 0;
}

// ==================== NURSE STATION THREAD ====================
unsigned int __stdcall nurse_station_thread(void *arg) {
    NurseStationData *data = (NurseStationData*)arg;
    
    safe_printf("\n[Nurse Station] CENTRAL MONITORING STATION ONLINE\n");
    safe_printf("[Nurse Station] Waiting for alerts from %d monitors...\n\n", data->num_monitors);
    
    AlertMessage alert;
    int alert_count = 0;
    int critical_count = 0;
    int expected_alerts = data->num_monitors * 8;  // Each monitor sends 8 readings
    
    // Create log file
    FILE *log = fopen("hospital_alerts.log", "w");
    fprintf(log, "HOSPITAL EMERGENCY SYSTEM - ALERT LOG\n");
    fprintf(log, "======================================\n\n");
    
    while (alert_count < expected_alerts) {
        if (read_pipe(data->read_pipe, &alert, sizeof(AlertMessage))) {
            alert_count++;
            
            // Log to file
            fprintf(log, "[%s] Monitor %d - Patient %d: [%s] %s\n", 
                    alert.timestamp, alert.monitor_id, alert.patient_id,
                    alert.severity, alert.message);
            
            // Display on console with ASCII symbols
            if (strcmp(alert.severity, "CRITICAL") == 0) {
                critical_count++;
                safe_printf("[NURSE] *** CRITICAL *** Patient %d - %s\n", 
                       alert.patient_id, alert.message);
                
                // Simulate emergency response
                if (critical_count % 2 == 0) {
                    safe_printf("[NURSE] --- CODE BLUE team dispatched to Patient %d\n", 
                           alert.patient_id);
                }
                
            } else if (strcmp(alert.severity, "WARNING") == 0) {
                safe_printf("[NURSE] *** WARNING *** Patient %d - %s\n", 
                       alert.patient_id, alert.message);
                safe_printf("[NURSE] --- Nurse assigned to check Patient %d\n", 
                       alert.patient_id);
            }
            
            // Small delay to let other threads print
            sleep_ms(10);
        }
    }
    
    fclose(log);
    
    double end_time = get_time_ms();
    double total_time = end_time - data->start_time;
    double throughput = (expected_alerts / total_time) * 1000; // alerts per second
    
    data->total_alerts = alert_count;
    data->critical_alerts = critical_count;
    
    safe_printf("\n========================================\n");
    safe_printf("NURSE STATION SUMMARY\n");
    safe_printf("========================================\n");
    safe_printf("Expected Alerts    : %d\n", expected_alerts);
    safe_printf("Processed (Actual) : %d\n", alert_count);
    safe_printf("Critical Alerts    : %d\n", critical_count);
    safe_printf("Total Time (ms)    : %.0f\n", total_time);
    safe_printf("Throughput         : %.1f alerts/sec\n", throughput);
    safe_printf("Log saved to       : hospital_alerts.log\n");
    safe_printf("========================================\n");
    
    return 0;
}

// ==================== MAIN FUNCTION ====================
int main() {
    // Create console mutex
    console_mutex = CreateMutex(NULL, FALSE, NULL);
    
    printf("\n============================================================\n");
    printf("     HOSPITAL EMERGENCY SYSTEM - IPC USING PIPES (Windows)\n");
    printf("============================================================\n");
    printf("Scenario: Multiple heart monitors sending data to nurse station\n");
    printf("          using Inter Process Communication (pipes)\n");
    printf("============================================================\n\n");
    
    // Fix console output for Windows
    SetConsoleOutputCP(CP_UTF8);
    
    srand(time(NULL));
    
    // Create pipe
    PipeHandle pipe;
    if (!create_pipe(&pipe)) {
        printf("Pipe creation failed\n");
        return 1;
    }
    
    // Start timing
    double start_time = get_time_ms();
    
    // Create monitor threads (instead of processes)
    HANDLE monitor_threads[3];
    MonitorThreadData monitor_data[3];
    int patient_ids[3] = {101, 102, 103};
    
    for (int i = 0; i < 3; i++) {
        monitor_data[i].monitor_id = i + 1;
        monitor_data[i].patient_id = patient_ids[i];
        monitor_data[i].write_pipe = &pipe;
        
        monitor_threads[i] = (HANDLE)_beginthreadex(
            NULL, 0, heart_monitor_thread, &monitor_data[i], 0, NULL
        );
    }
    
    // Small delay to ensure monitors start before nurse station
    sleep_ms(100);
    
    // Create nurse station thread
    NurseStationData nurse_data;
    nurse_data.read_pipe = &pipe;
    nurse_data.num_monitors = 3;
    nurse_data.start_time = start_time;
    
    HANDLE nurse_thread = (HANDLE)_beginthreadex(
        NULL, 0, nurse_station_thread, &nurse_data, 0, NULL
    );
    
    // Wait for all threads to complete
    WaitForMultipleObjects(3, monitor_threads, TRUE, INFINITE);
    WaitForSingleObject(nurse_thread, INFINITE);
    
    // Close handles
    for (int i = 0; i < 3; i++) {
        CloseHandle(monitor_threads[i]);
    }
    CloseHandle(nurse_thread);
    close_pipe(&pipe);
    CloseHandle(console_mutex);
    
    printf("\n============================================================\n");
    printf("     IPC SIMULATION COMPLETE\n");
    printf("============================================================\n");
    printf("OK - Anonymous pipes: Heart monitors -> Nurse station\n");
    printf("OK - All patient alerts processed successfully\n");
    printf("============================================================\n\n");
    
    return 0;
}