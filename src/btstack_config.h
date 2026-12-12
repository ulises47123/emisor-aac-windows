// Configuración de BTstack para el emisor AAC (Windows + WinUSB, solo Bluetooth clásico).
#ifndef BTSTACK_CONFIG_H
#define BTSTACK_CONFIG_H

// Puerto
#define HAVE_ASSERT
#define HAVE_BTSTACK_STDIN
#define HAVE_MALLOC
#define HAVE_POSIX_FILE_IO
#define HAVE_POSIX_TIME

// Funciones
#define ENABLE_CLASSIC
#define ENABLE_A2DP_EXPLICIT_CONFIG   // el programa elige el códec (AAC) en vez de SBC automático
#define ENABLE_LOG_ERROR
#define ENABLE_LOG_INFO
#define ENABLE_PRINTF_HEXDUMP

// Tamaños
#define HCI_ACL_PAYLOAD_SIZE (1691 + 4)
#define HCI_INCOMING_PRE_BUFFER_SIZE 14

#define NVM_NUM_DEVICE_DB_ENTRIES 16
#define NVM_NUM_LINK_KEYS 16

#endif
