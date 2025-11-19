#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include "scheduler2.h"

/*
     GLOBAL DATA FROM GUI
   */

Teacher teachers[MAX_TEACHERS];
Subject subjects[MAX_SUBJECTS];
Section sections[MAX_SECTIONS];

int teacher_count = 0;
int subject_count = 0;
int section_count = 0;

const char *dayNames[DAYS] = {"MON","TUE","WED","THU","FRI","SAT"};
const char *timeSlots[PERIODS] = {
    "08:00-08:55","08:55-09:50","10:10-11:05","11:05-12:00",
    "12:00-12:55","12:55-01:50","02:10-03:05","03:05-04:00",
    "04:00-04:55","04:55-05:50"
};

/* teacherBusy[t][day][period] = 1 when teacher is occupied anywhere */
static int teacherBusy[MAX_TEACHERS][DAYS][PERIODS];


/*   UTILITY*/

int findTeacherIndexByID(const char *id)
{
    for (int i = 0; i < teacher_count; i++)
        if (strcmp(teachers[i].id, id) == 0)
            return i;
    return -1;
}

int get_day_index_from_name(const char *day)
{
    for (int i = 0; i < DAYS; i++)
        if (strcasecmp(day, dayNames[i]) == 0)
            return i;
    return -1;
}

static void clear_all_slots()
{
    for (int t = 0; t < teacher_count; t++)
        for (int d = 0; d < DAYS; d++)
            for (int p = 0; p < PERIODS; p++)
                teacherBusy[t][d][p] = 0;

    for (int s = 0; s < section_count; s++)
        for (int d = 0; d < DAYS; d++)
            for (int p = 0; p < PERIODS; p++)
                sections[s].slots[d][p] = -1;
}

/*
     ADVANCED CODE-1 LOGIC 
   

/* Check: same subject twice on same day? */
static int has_today(int sec, int d, int subj)
{
    for (int p = 0; p < PERIODS; p++)
        if (sections[sec].slots[d][p] == subj)
            return 1;
    return 0;
}

/* Build subject order sorted by remaining workload DESC */
static int build_order(int remaining[], int order[])
{
    int oc = 0;

    for (int i = 0; i < subject_count; i++)
        if (remaining[i] > 0)
            order[oc++] = i;

    /* insertion sort */
    for (int i = 1; i < oc; i++)
    {
        int key = order[i];
        int j = i - 1;

        while (j >= 0 && remaining[order[j]] < remaining[key])
        {
            order[j+1] = order[j];
            j--;
        }
        order[j+1] = key;
    }

    return oc;
}

/* Code-1 subject picker */
static int pick_subject_advanced(int sec, int d, int p, int remaining[])
{
    int order[MAX_SUBJECTS];
    int oc = build_order(remaining, order);

    for (int i = 0; i < oc; i++)
    {
        int s = order[i];

        if (has_today(sec, d, s)) continue;

        int tidx = findTeacherIndexByID(subjects[s].teacherID);
        if (tidx < 0) continue;

        if (teacherBusy[tidx][d][p]) continue;

        return s;
    }

    return -1;
}

/* INTERLEAVED INITIAL PASS — EXACTLY LIKE CODE-1 */
static void interleaved_initial(int remaining[][MAX_SUBJECTS])
{
    for (int d = 0; d < DAYS; d++)
    {
        for (int p = 0; p < PERIODS; p++)
        {
            for (int sec = 0; sec < section_count; sec++)
            {
                /* count how many placed today */
                int count_today = 0;
                for (int pp = 0; pp < PERIODS; pp++)
                    if (sections[sec].slots[d][pp] != -1)
                        count_today++;

                int target = 4 + (rand() % 2);  // 4 or 5

                if (count_today >= target) continue;

                int sidx = pick_subject_advanced(sec, d, p, remaining[sec]);
                if (sidx >= 0)
                {
                    sections[sec].slots[d][p] = sidx;
                    remaining[sec][sidx]--;

                    int tidx = findTeacherIndexByID(subjects[sidx].teacherID);
                    if (tidx >= 0)
                        teacherBusy[tidx][d][p] = 1;
                }
            }
        }
    }
}

/* FORCE-FILL REMAINING EXACT CODE-1 LOGIC */
static void force_fill(int remaining[][MAX_SUBJECTS])
{
    int progress = 1;

    while (progress)
    {
        progress = 0;

        for (int sec = 0; sec < section_count; sec++)
        {
            for (int s = 0; s < subject_count; s++)
            {
                while (remaining[sec][s] > 0)
                {
                    int placed = 0;

                    for (int d = 0; d < DAYS && !placed; d++)
                    {
                        for (int p = 0; p < PERIODS && !placed; p++)
                        {
                            if (sections[sec].slots[d][p] != -1) continue;

                            int tidx = findTeacherIndexByID(subjects[s].teacherID);
                            if (tidx < 0) continue;
                            if (teacherBusy[tidx][d][p]) continue;

                            sections[sec].slots[d][p] = s;
                            remaining[sec][s]--;
                            teacherBusy[tidx][d][p] = 1;

                            placed = 1;
                            progress = 1;
                        }
                    }

                    if (!placed) break;  // cannot place now
                }
            }
        }
    }
}

/*  MAIN: EXACT CODE-1 ALGORITHM= */

void generate_timetable()
{
    srand(time(NULL));

    clear_all_slots();

    static int remaining[MAX_SECTIONS][MAX_SUBJECTS];

    for (int sec = 0; sec < section_count; sec++)
        for (int s = 0; s < subject_count; s++)
            remaining[sec][s] = subjects[s].workload;

    /* EXACT same steps as Code-1 */
    interleaved_initial(remaining);
    force_fill(remaining);
}