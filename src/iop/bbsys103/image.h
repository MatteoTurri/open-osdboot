/* Disc records in the shared authentication image. */

#ifndef BBSYS103_IMAGE_H
#define BBSYS103_IMAGE_H

#include <types.h>
#include <auth_image.h>
#include <auth_record.h>

#define DISC_ID_SIZE  5
#define TITLE_ID_SIZE 9

int image_command(volatile u_char **command, u_char *image, u_int header, u_int size);
int disc_record_slot(u_char **slot, u_char *image, u_int header, u_int size);
int title_record_slot(u_char **slot, u_char *image, u_int header, u_int size);
int make_disc_record(u_char *out, u_char *id, u_char *clock);
int make_title_record(u_char *out, u_char *title, u_char *clock);

#endif /* BBSYS103_IMAGE_H */
