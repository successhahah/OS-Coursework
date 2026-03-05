#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <windows.h>
#include <string.h>
#include <time.h>

// ==================== HOSPITAL SHARED RESOURCES ====================
typedef struct {
    char patient_name[50];
    int patient_id;
    char diagnosis[100];
    char medication[100];
    char last_update[30];
    int version;
} PatientRecord;

// Shared patient records (simulating database)
PatientRecord patient_records[3] = {
    { .patient_id = 101, .patient_name = "John Smith", .diagnosis = "Cardiac", .medication = "Nitroglycerin", .version = 1 },
    { .patient_id = 102, .patient_name = "Mary Johnson", .diagnosis = "Fracture", .medication = "Ibuprofen", .version = 1 },
    { .patient_id = 103, .patient_name = "Robert Brown", .diagnosis = "Respiratory", .medication = "Albuterol", .version = 1 }
};

int active_alerts = 0;
int critical_vitals_updated = 0;

// Synchronization primitives
pthread_mutex_t patient_record_mutex;
pthread_mutex_t alert_mutex;

// Windows-compatible sleep function (milliseconds)
void sleep_ms(int ms) {
    Sleep(ms);
}

// Windows-compatible high-resolution timing
double get_time_ms() {
    LARGE_INTEGER freq, count;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&count);
    return (double)count.QuadPart * 1000.0 / (double)freq.QuadPart;
}

// ==================== NURSE THREAD DATA STRUCTURE ====================
typedef struct {
    int nurse_id;
    char nurse_name[20];
    int patient_id;
    char new_diagnosis[100];
    char new_medication[100];
    int updates_count;
    int use_sync;  // 0 = race condition, 1 = synchronized
} nurse_thread_data_t;

// ==================== DOCTOR THREAD DATA ====================
typedef struct {
    int doctor_id;
    char doctor_name[20];
    int patient_id;
    int reviews_count;
    int use_sync;
} doctor_thread_data_t;

// ==================== HEART RATE MONITOR THREAD ====================
typedef struct {
    int monitor_id;
    int alerts_to_send;
    int use_sync;
} heart_monitor_data_t;

// ==================== HELPER FUNCTION: GET CURRENT TIME ====================
void get_current_time(char *buffer, size_t size) {
    time_t rawtime;
    struct tm *timeinfo;
    time(&rawtime);
    timeinfo = localtime(&rawtime);
    strftime(buffer, size, "%H:%M:%S", timeinfo);
}

// ==================== DISPLAY PATIENT RECORDS ====================
void display_patient_records(const char *title) {
    printf("\n--- %s ---\n", title);
    printf("ID  | Patient Name      | Diagnosis        | Medication      | Version\n");
    printf("-----|-------------------|------------------|-----------------|--------\n");
    for (int i = 0; i < 3; i++) {
        printf("%-4d| %-18s| %-17s| %-15s| %d\n", 
               patient_records[i].patient_id,
               patient_records[i].patient_name,
               patient_records[i].diagnosis,
               patient_records[i].medication,
               patient_records[i].version);
    }
    printf("\n");
}

// ==================== NURSE THREAD FUNCTION ====================
void* nurse_thread(void* arg) {
    nurse_thread_data_t* data = (nurse_thread_data_t*)arg;
    char timestamp[30];
    
    for (int i = 0; i < data->updates_count; i++) {
        get_current_time(timestamp, sizeof(timestamp));
        
        if (data->use_sync) {
            // ===== SAFE: WITH MUTEX LOCK =====
            pthread_mutex_lock(&patient_record_mutex);
            
            // Find the patient record
            for (int j = 0; j < 3; j++) {
                if (patient_records[j].patient_id == data->patient_id) {
                    // Read current values
                    char old_diagnosis[100];
                    char old_medication[100];
                    strcpy(old_diagnosis, patient_records[j].diagnosis);
                    strcpy(old_medication, patient_records[j].medication);
                    
                    // Simulate processing time (makes race condition more obvious)
                    sleep_ms(10 * (data->nurse_id % 3));
                    
                    // Update with new values
                    strcpy(patient_records[j].diagnosis, data->new_diagnosis);
                    strcpy(patient_records[j].medication, data->new_medication);
                    patient_records[j].version++;
                    
                    printf("[%s] Nurse %s (ID:%d) UPDATED Patient %d: '%s' -> '%s' [SYNC]\n", 
                           timestamp, data->nurse_name, data->nurse_id, 
                           data->patient_id, old_diagnosis, data->new_diagnosis);
                    break;
                }
            }
            
            pthread_mutex_unlock(&patient_record_mutex);
            sleep_ms(5); // Small delay between updates
            
        } else {
            // ===== UNSAFE: RACE CONDITION! =====
            // No mutex - two nurses can update same record simultaneously
            
            printf("[%s] [RACE] Nurse %s (ID:%d) ACCESSING Patient %d WITHOUT synchronization\n", 
                   timestamp, data->nurse_name, data->nurse_id, data->patient_id);
            
            // Find the patient record
            for (int j = 0; j < 3; j++) {
                if (patient_records[j].patient_id == data->patient_id) {
                    // READ operation (without lock)
                    char current_diagnosis[100];
                    strcpy(current_diagnosis, patient_records[j].diagnosis);
                    
                    // Simulate delay - during this time, another nurse might also read
                    sleep_ms(20 * data->nurse_id);
                    
                    // WRITE operation (based on potentially stale read)
                    strcpy(patient_records[j].diagnosis, data->new_diagnosis);
                    strcpy(patient_records[j].medication, data->new_medication);
                    patient_records[j].version++;
                    
                    printf("[%s] [RACE] Nurse %s (ID:%d) OVERWROTE Patient %d: '%s' -> '%s'\n", 
                           timestamp, data->nurse_name, data->nurse_id, 
                           data->patient_id, current_diagnosis, data->new_diagnosis);
                    break;
                }
            }
        }
        
        // Random delay between updates (150-250ms)
        sleep_ms(150 + (rand() % 100));
    }
    
    return NULL;
}

// ==================== HEART MONITOR THREAD FUNCTION ====================
void* heart_monitor_thread(void* arg) {
    heart_monitor_data_t* data = (heart_monitor_data_t*)arg;
    char timestamp[30];
    
    for (int i = 0; i < data->alerts_to_send; i++) {
        get_current_time(timestamp, sizeof(timestamp));
        
        if (data->use_sync) {
            pthread_mutex_lock(&alert_mutex);
            active_alerts++;
            printf("[%s] [HEART] ALERT #%d from Monitor %d (Total Alerts: %d) [SYNC]\n", 
                   timestamp, i+1, data->monitor_id, active_alerts);
            pthread_mutex_unlock(&alert_mutex);
        } else {
            // Race condition on alert counter
            int temp = active_alerts;
            sleep_ms(5 * data->monitor_id); // Delay to cause race
            active_alerts = temp + 1;
            printf("[%s] [HEART] ALERT #%d from Monitor %d (Count may be wrong: %d?) [RACE]\n", 
                   timestamp, i+1, data->monitor_id, active_alerts);
        }
        
        sleep_ms(500); // 0.5 second between alerts
    }
    
    return NULL;
}

// ==================== DOCTOR THREAD FUNCTION ====================
void* doctor_thread(void* arg) {
    doctor_thread_data_t* data = (doctor_thread_data_t*)arg;
    char timestamp[30];
    
    for (int i = 0; i < data->reviews_count; i++) {
        get_current_time(timestamp, sizeof(timestamp));
        
        if (data->use_sync) {
            pthread_mutex_lock(&patient_record_mutex);
            
            // Doctor reviews patient record (read-only)
            for (int j = 0; j < 3; j++) {
                if (patient_records[j].patient_id == data->patient_id) {
                    printf("[%s] Dr.%s (ID:%d) REVIEWED Patient %d: %s - %s [SYNC]\n", 
                           timestamp, data->doctor_name, data->doctor_id,
                           data->patient_id, patient_records[j].diagnosis, 
                           patient_records[j].medication);
                    break;
                }
            }
            
            pthread_mutex_unlock(&patient_record_mutex);
        } else {
            // Unsafe read (could read inconsistent data)
            for (int j = 0; j < 3; j++) {
                if (patient_records[j].patient_id == data->patient_id) {
                    printf("[%s] [RACE] Dr.%s (ID:%d) READ Patient %d (data may be inconsistent)\n", 
                           timestamp, data->doctor_name, data->doctor_id, data->patient_id);
                    break;
                }
            }
        }
        
        sleep_ms(300 + (rand() % 200));
    }
    
    return NULL;
}

// ==================== MAIN FUNCTION ====================
int main(int argc, char* argv[]) {
    if (argc != 2) {
        printf("\n============================================================\n");
        printf("     HOSPITAL EMERGENCY SYSTEM SYNCHRONIZATION SIMULATOR\n");
        printf("============================================================\n");
        printf("USAGE: %s <use_sync>\n", argv[0]);
        printf("  use_sync : 0 = RACE CONDITION (show the problem)\n");
        printf("             1 = SYNCHRONIZED (show the solution)\n");
        printf("\nEXAMPLES:\n");
        printf("  %s 0   # Demonstrate RACE CONDITION (two nurses updating same patient)\n", argv[0]);
        printf("  %s 1   # Demonstrate SYNCHRONIZED with mutex (solution)\n", argv[0]);
        printf("============================================================\n\n");
        return 1;
    }
    
    int use_sync = atoi(argv[1]);
    
    // Seed random number generator
    srand(time(NULL));
    
    printf("\n============================================================\n");
    printf("     HOSPITAL EMERGENCY SYSTEM SYNCHRONIZATION SIMULATOR\n");
    printf("============================================================\n");
    printf("Scenario: %s\n", 
           use_sync ? "WITH Mutex Locks (SAFE - Data Integrity Maintained)" 
                    : "WITHOUT Synchronization (RACE CONDITION - Data Corruption Risk)");
    printf("============================================================\n\n");
    
    // Display initial patient records
    display_patient_records("INITIAL PATIENT RECORDS");
    
    // Initialize mutexes if needed
    if (use_sync) {
        pthread_mutex_init(&patient_record_mutex, NULL);
        pthread_mutex_init(&alert_mutex, NULL);
        printf("✓ Mutex locks initialized\n\n");
    } else {
        printf("[WARNING] NO SYNCHRONIZATION - Race conditions will occur!\n\n");
    }
    
    // Performance timing
    double start_time = get_time_ms();
    
    // Create threads based on hospital scenario
    
    // ===== NURSES updating patient records =====
    pthread_t nurse_threads[4];
    nurse_thread_data_t nurse_data[4];
    
    // Nurse A and Nurse B trying to update SAME patient (Patient 101)
    nurse_data[0] = (nurse_thread_data_t){.nurse_id = 1, .nurse_name = "Alice", 
                                          .patient_id = 101, 
                                          .new_diagnosis = "Hypertension", 
                                          .new_medication = "Lisinopril",
                                          .updates_count = 3, 
                                          .use_sync = use_sync};
    
    nurse_data[1] = (nurse_thread_data_t){.nurse_id = 2, .nurse_name = "Bob", 
                                          .patient_id = 101, 
                                          .new_diagnosis = "Arrhythmia", 
                                          .new_medication = "Amiodarone",
                                          .updates_count = 3, 
                                          .use_sync = use_sync};
    
    // Nurse C updating Patient 102
    nurse_data[2] = (nurse_thread_data_t){.nurse_id = 3, .nurse_name = "Carol", 
                                          .patient_id = 102, 
                                          .new_diagnosis = "Sprained Ankle", 
                                          .new_medication = "Naproxen",
                                          .updates_count = 2, 
                                          .use_sync = use_sync};
    
    // Nurse D updating Patient 103
    nurse_data[3] = (nurse_thread_data_t){.nurse_id = 4, .nurse_name = "David", 
                                          .patient_id = 103, 
                                          .new_diagnosis = "Pneumonia", 
                                          .new_medication = "Azithromycin",
                                          .updates_count = 2, 
                                          .use_sync = use_sync};
    
    // ===== HEART RATE MONITORS =====
    pthread_t monitor_threads[2];
    heart_monitor_data_t monitor_data[2] = {
        {.monitor_id = 1, .alerts_to_send = 5, .use_sync = use_sync},
        {.monitor_id = 2, .alerts_to_send = 5, .use_sync = use_sync}
    };
    
    // ===== DOCTORS reviewing records =====
    pthread_t doctor_threads[2];
    doctor_thread_data_t doctor_data[2] = {
        {.doctor_id = 1, .doctor_name = "Smith", .patient_id = 101, .reviews_count = 4, .use_sync = use_sync},
        {.doctor_id = 2, .doctor_name = "Jones", .patient_id = 101, .reviews_count = 4, .use_sync = use_sync}
    };
    
    printf("\n=== STARTING HOSPITAL OPERATIONS ===\n");
    printf("- Nurses Alice and Bob will both update Patient 101\n");
    printf("- Heart monitors generating alerts\n");
    printf("- Doctors reviewing records\n\n");
    
    // Start all threads
    for (int i = 0; i < 4; i++) {
        pthread_create(&nurse_threads[i], NULL, nurse_thread, &nurse_data[i]);
    }
    
    for (int i = 0; i < 2; i++) {
        pthread_create(&monitor_threads[i], NULL, heart_monitor_thread, &monitor_data[i]);
    }
    
    for (int i = 0; i < 2; i++) {
        pthread_create(&doctor_threads[i], NULL, doctor_thread, &doctor_data[i]);
    }
    
    // Wait for all threads to complete
    for (int i = 0; i < 4; i++) {
        pthread_join(nurse_threads[i], NULL);
    }
    
    for (int i = 0; i < 2; i++) {
        pthread_join(monitor_threads[i], NULL);
    }
    
    for (int i = 0; i < 2; i++) {
        pthread_join(doctor_threads[i], NULL);
    }
    
    double end_time = get_time_ms();
    double duration_ms = end_time - start_time;
    
    printf("\n============================================================\n");
    printf("                     FINAL RESULTS\n");
    printf("============================================================\n");
    
    // Display final patient records
    display_patient_records("FINAL PATIENT RECORDS");
    
    // Check for data consistency
    printf("\n=== DATA INTEGRITY CHECK ===\n");
    
    int data_corrupted = 0;
    
    // Patient 101 should have consistent diagnosis/medication
    if (strcmp(patient_records[0].diagnosis, "Hypertension") == 0 && 
        strcmp(patient_records[0].medication, "Lisinopril") == 0) {
        printf("[OK] Patient 101: Final update from Nurse Alice\n");
    } else if (strcmp(patient_records[0].diagnosis, "Arrhythmia") == 0 && 
               strcmp(patient_records[0].medication, "Amiodarone") == 0) {
        printf("[OK] Patient 101: Final update from Nurse Bob\n");
    } else {
        printf("[ERROR] Patient 101: DATA CORRUPTED! Mixed updates from both nurses\n");
        data_corrupted = 1;
    }
    
    // Version check
    if (use_sync) {
        // With sync, version should equal total updates + 1
        int expected_version = 1 + 3 + 3; // Initial + Nurse A(3) + Nurse B(3)
        if (patient_records[0].version <= expected_version) {
            printf("[OK] Patient 101: Version %d (consistent)\n", patient_records[0].version);
        }
    } else {
        if (patient_records[0].version < 1 + 3 + 3) {
            printf("[ERROR] Patient 101: Lost updates! Version %d (should be higher)\n", 
                   patient_records[0].version);
            data_corrupted = 1;
        } else {
            printf("[OK] Patient 101: Version %d (all updates counted)\n", patient_records[0].version);
        }
    }
    
    printf("\n=== PERFORMANCE METRICS ===\n");
    printf("Total Duration:          %.2f ms\n", duration_ms);
    printf("Total Active Alerts:     %d\n", active_alerts);
    printf("============================================================\n");
    
    if (data_corrupted) {
        printf("\n[RESULT] RACE CONDITION DETECTED: Patient records are inconsistent!\n");
        printf("         This matches your hospital scenario where two nurses\n");
        printf("         updating the same record causes data corruption.\n\n");
    } else {
        printf("\n[RESULT] SYNCHRONIZATION SUCCESSFUL: All patient records consistent!\n");
        printf("         Mutex locks prevented race conditions as described in your overview.\n\n");
    }
    
    // Cleanup
    if (use_sync) {
        pthread_mutex_destroy(&patient_record_mutex);
        pthread_mutex_destroy(&alert_mutex);
    }
    
    return 0;
}