#ifndef SCHEDULER_H
#define SCHEDULER_H

#include <gtk/gtk.h>

#define MAX_TEACHERS 100
#define MAX_SUBJECTS 100
#define MAX_SECTIONS 10
#define MAX_NAME 128

/* REAL values */
#define DAYS 6
#define PERIODS 10

/* ===========================================
   DATA STRUCTURES
   =========================================== */

typedef struct {
    char id[32];
    char name[MAX_NAME];
} Teacher;

typedef struct {
    char code[32];
    char name[MAX_NAME];
    char teacherID[32];
    int workload;          /* periods per week per section */
} Subject;

typedef struct {
    char name[32];
    int slots[DAYS][PERIODS];  /* subject index or -1 */
} Section;

/* ===========================================
   GLOBALS (provided/filled by GUI)
   =========================================== */

extern Teacher teachers[MAX_TEACHERS];
extern Subject subjects[MAX_SUBJECTS];
extern Section sections[MAX_SECTIONS];

extern int teacher_count;
extern int subject_count;
extern int section_count;

/* GUI reference arrays */
extern const char *dayNames[DAYS];
extern const char *timeSlots[PERIODS];

/* ===========================================
   HELPER FUNCTIONS
   =========================================== */

int findTeacherIndexByID(const char *id);
int get_day_index_from_name(const char *day);

/* ===========================================
   MAIN SCHEDULER
   =========================================== */

void generate_timetable();   /* GUI calls this */

#endif