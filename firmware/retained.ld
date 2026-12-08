/* Retain a one-shot boot request across software reset, outside startup .bss. */
SECTIONS
{
  .noinit (NOLOAD) :
  {
    . = ALIGN(8);
    KEEP(*(.noinit))
    . = ALIGN(8);
  }
}
INSERT AFTER .bss;
