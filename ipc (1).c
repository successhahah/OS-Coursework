#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <sys/stat.h>    // For mkfifo
#include <fcntl.h>        // For O_* constants
#include <time.h>
#include <signal.h>
#include <errno.h>

// ==================== HOSPITAL IPC USING PIPES ====================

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

// Get current timestamp
void get_timestamp(char *buffer, size_t size) {
    time_t rawtime;
    struct tm *timeinfo;
    time(&rawtime);
    timeinfo = localtime(&rawtime);
    strftime(buffer, size, "%H:%M:%S", timeinfo);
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

// ==================== HEART MONITOR PROCESS ====================
void heart_monitor_process(int monitor_id, int patient_id, int write_pipe) {
    printf("[Monitor %d] Started monitoring Patient %d\n", monitor_id, patient_id);
    
    int alert_count = 0;
    for (int i = 0; i < 8; i++) {  // Send 8 readings
        sleep(1);  // Monitor every second
        
        // Generate vital signs
        VitalSigns vs = generate_vitals(monitor_id, patient_id);
        
        // Get timestamp for start
        char start_time[30];
        get_timestamp(start_time, sizeof(start_time));
        
        printf("[START] Monitor %d reading Patient %d at %s\n", 
               monitor_id, patient_id, start_time);
        
        // Create alert if critical
        if (is_critical(&vs)) {
            AlertMessage alert = create_alert(&vs);
            
            // Send alert through pipe to nurse station
            write(write_pipe, &alert, sizeof(AlertMessage));
            alert_count++;
            
            char finish_time[30];
            get_timestamp(finish_time, sizeof(finish_time));
            
            printf("[FINISH] Monitor %d sent %s alert for Patient %d at %s\n", 
                   monitor_id, alert.severity, patient_id, finish_time);
        } else {
            char finish_time[30];
            get_timestamp(finish_time, sizeof(finish_time));
            
            printf("[FINISH] Monitor %d normal reading for Patient %d at %s\n", 
                   monitor_id, patient_id, finish_time);
        }
    }
    
    printf("[Monitor %d] Monitoring complete. Sent %d alerts\n", monitor_id, alert_count);
    close(write_pipe);
    exit(0);
}

// ==================== NURSE STATION PROCESS ====================
void nurse_station_process(int read_pipe, int num_monitors) {
    printf("\n[Nurse Station] CENTRAL MONITORING STATION ONLINE\n");
    printf("[Nurse Station] Waiting for alerts from %d monitors...\n\n", num_monitors);
    
    AlertMessage alert;
    int alert_count = 0;
    int critical_count = 0;
    int expected_alerts = num_monitors * 8;  // Each monitor sends 8 readings
    
    // Create log file
    FILE *log = fopen("hospital_alerts.log", "w");
    fprintf(log, "HOSPITAL EMERGENCY SYSTEM - ALERT LOG\n");
    fprintf(log, "======================================\n\n");
    
    while (alert_count < expected_alerts) {
        int bytes = read(read_pipe, &alert, sizeof(AlertMessage));
        
        if (bytes > 0) {
            alert_count++;
            
            // Log to file
            fprintf(log, "[%s] Monitor %d - Patient %d: [%s] %s\n", 
                    alert.timestamp, alert.monitor_id, alert.patient_id,
                    alert.severity, alert.message);
            
            // Display on console
            if (strcmp(alert.severity, "CRITICAL") == 0) {
                critical_count++;
                printf("[NURSE] 🔴 CRITICAL: Patient %d - %s\n", 
                       alert.patient_id, alert.message);
                
                // Simulate emergency response
                if (critical_count % 2 == 0) {
                    printf("[NURSE] 🏥 CODE BLUE team dispatched to Patient %d\n", 
                           alert.patient_id);
                }
                
            } else if (strcmp(alert.severity, "WARNING") == 0) {
                printf("[NURSE] 🟡 WARNING: Patient %d - %s\n", 
                       alert.patient_id, alert.message);
                printf("[NURSE] 👩‍⚕️ Nurse assigned to check Patient %d\n", 
                       alert.patient_id);
            }
        }
    }
    
    fclose(log);
    
    printf("\n========================================\n");
    printf("NURSE STATION SUMMARY\n");
    printf("========================================\n");
    printf("Expected Alerts    : %d\n", expected_alerts);
    printf("Processed (Actual) : %d\n", alert_count);
    printf("Critical Alerts    : %d\n", critical_count);
    printf("Log saved to       : hospital_alerts.log\n");
    printf("========================================\n");
}

// ==================== DOCTOR CONSULTATION PROCESS (Named Pipe) ====================
void doctor_consultation_process() {
    printf("\n[Doctor] Starting consultation service...\n");
    
    // Create a named pipe (FIFO) for doctor consultations
    const char *fifo_path = "consultation_fifo";
    
    // Remove existing FIFO if any
    unlink(fifo_path);
    
    // Create new FIFO
    if (mkfifo(fifo_path, 0666) == -1) {
        if (errno != EEXIST) {
            perror("mkfifo failed");
            return;
        }
    }
    
    printf("[Doctor] Ready for consultations (waiting for requests)...\n");
    
    // Open FIFO for reading
    int fifo_fd = open(fifo_path, O_RDONLY);
    if (fifo_fd == -1) {
        perror("Failed to open FIFO");
        return;
    }
    
    char consultation_req[256];
    int bytes_read;
    
    // Read consultation requests
    while ((bytes_read = read(fifo_fd, consultation_req, sizeof(consultation_req) - 1)) > 0) {
        consultation_req[bytes_read] = '\0';
        printf("\n[Doctor] 📋 Received consultation request: %s", consultation_req);
        printf("[Doctor] Analyzing patient data...\n");
        sleep(2);
        printf("[Doctor] ✅ Recommendation sent to nurse station\n");
    }
    
    close(fifo_fd);
    unlink(fifo_path);
}

// ==================== MAIN FUNCTION ====================
int main() {
    printf("\n============================================================\n");
    printf("     HOSPITAL EMERGENCY SYSTEM - IPC USING PIPES\n");
    printf("============================================================\n");
    printf("Scenario: Multiple heart monitors sending data to nurse station\n");
    printf("          using Inter Process Communication (pipes)\n");
    printf("============================================================\n\n");
    
    srand(time(NULL));
    
    int pipefd[2];
    
    // Create the pipe
    if (pipe(pipefd) == -1) {
        perror("Pipe creation failed");
        exit(1);
    }
    
    // Create monitor processes
    pid_t monitors[3];
    int patient_ids[3] = {101, 102, 103};  // Three patients
    
    for (int i = 0; i < 3; i++) {
        monitors[i] = fork();
        
        if (monitors[i] == 0) {
            // Child process - Heart Rate Monitor
            close(pipefd[0]);  // Close read end
            heart_monitor_process(i + 1, patient_ids[i], pipefd[1]);
        }
    }
    
    // Optional: Create doctor consultation process (using named pipes)
    pid_t doctor_pid = fork();
    if (doctor_pid == 0) {
        doctor_consultation_process();
        exit(0);
    }
    
    // Parent process - Nurse Station
    close(pipefd[1]);  // Close write end
    nurse_station_process(pipefd[0], 3);
    
    // Wait for all monitors to finish
    for (int i = 0; i < 3; i++) {
        wait(NULL);
    }
    
    // Send a test consultation request to doctor
    printf("\n[Nurse Station] Requesting doctor consultation...\n");
    int fifo_fd = open("consultation_fifo", O_WRONLY);
    if (fifo_fd != -1) {
        char request[] = "Patient 101 - Irregular heartbeat pattern detected\n";
        write(fifo_fd, request, strlen(request));
        close(fifo_fd);
    }
    
    sleep(3);  // Give doctor time to respond
    kill(doctor_pid, SIGTERM);  // Stop doctor process
    wait(NULL);
    
    printf("\n============================================================\n");
    printf("     IPC SIMULATION COMPLETE\n");
    printf("============================================================\n");
    printf("✓ Unnamed pipes: Heart monitors → Nurse station\n");
    printf("✓ Named pipe (FIFO): Nurse station → Doctor consultation\n");
    printf("✓ All patient alerts processed successfully\n");
    printf("============================================================\n\n");
    
    return 0;
}
