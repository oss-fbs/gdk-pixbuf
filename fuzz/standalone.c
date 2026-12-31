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
