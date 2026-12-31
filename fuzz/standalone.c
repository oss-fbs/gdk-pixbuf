/* Copyright (C) 2026 Randy Butler
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see <http://www.gnu.org/licenses/>.
 */

/* File-reading main for -Dfuzzing=standalone. libFuzzer mode does not
 * compile this file: -fsanitize=fuzzer provides main and calls
 * LLVMFuzzerTestOneInput. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <gdk-pixbuf/gdk-pixbuf.h>

int LLVMFuzzerTestOneInput (const uint8_t *data, size_t size);

int
main (int argc, char **argv)
{
  int i;

  if (argc < 2)
    {
      fprintf (stderr, "usage: %s FILE...\n", argv[0] != NULL ? argv[0] : "fuzz");
      return 2;
    }

  for (i = 1; i < argc; i++)
    {
      char *contents = NULL;
      gsize len = 0;
      GError *error = NULL;

      if (!g_file_get_contents (argv[i], &contents, &len, &error))
        {
          fprintf (stderr, "%s\n", error->message);
          g_clear_error (&error);
          return 1;
        }
      (void) LLVMFuzzerTestOneInput ((const uint8_t *) contents, len);
      g_free (contents);
    }

  return 0;
}
