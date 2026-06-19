#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BLOCK_SIZE 4096
#define RAID_MAGIC 0x52414944
#define MAX_RAID_INODES 128
#define NUM_RAID_BLOCKS 256
#define LOG_STATE_EMPTY 0
#define LOG_STATE_PENDING 1
#define LOG_STATE_COMMITTED 2

struct raid_inode {
    int used;
    int size;
    int logical_block_id;
};

struct raid_metadata {
    int magic;
    int num_inodes;
    int num_blocks;
    struct raid_inode inodes[MAX_RAID_INODES];
};

struct transaction_log {
    int magic;
    int state;
    int inode_number;
    int block_id;
    int size;
    char data[BLOCK_SIZE];
};

static void die(const char *message) {
    perror(message);
    exit(EXIT_FAILURE);
}

static long block_offset(int block_id) {
    return (long)block_id * BLOCK_SIZE;
}

static FILE *open_file(const char *path, const char *mode) {
    FILE *file = fopen(path, mode);
    if (!file) {
        die(path);
    }
    return file;
}

static void write_exact(FILE *file, const void *buffer, size_t size) {
    if (fwrite(buffer, 1, size, file) != size) {
        die("fwrite");
    }
    fflush(file);
}

static void read_exact(FILE *file, void *buffer, size_t size) {
    if (fread(buffer, 1, size, file) != size) {
        die("fread");
    }
}

static void create_zeroed_disk(const char *path) {
    FILE *disk = open_file(path, "wb");
    unsigned char zero[BLOCK_SIZE] = {0};
    for (int i = 0; i < NUM_RAID_BLOCKS; i++) {
        write_exact(disk, zero, sizeof(zero));
    }
    fclose(disk);
}

static void write_block(const char *path, int block_id, const void *buffer) {
    FILE *disk = open_file(path, "rb+");
    if (block_id < 0 || block_id >= NUM_RAID_BLOCKS) {
        fprintf(stderr, "bloco fora do intervalo\n");
        exit(EXIT_FAILURE);
    }
    if (fseek(disk, block_offset(block_id), SEEK_SET) != 0) {
        die("fseek");
    }
    write_exact(disk, buffer, BLOCK_SIZE);
    fclose(disk);
}

static void read_block(const char *path, int block_id, void *buffer) {
    FILE *disk = open_file(path, "rb");
    if (block_id < 0 || block_id >= NUM_RAID_BLOCKS) {
        fprintf(stderr, "bloco fora do intervalo\n");
        exit(EXIT_FAILURE);
    }
    if (fseek(disk, block_offset(block_id), SEEK_SET) != 0) {
        die("fseek");
    }
    read_exact(disk, buffer, BLOCK_SIZE);
    fclose(disk);
}

static void init_metadata(const char *path) {
    struct raid_metadata metadata;
    memset(&metadata, 0, sizeof(metadata));
    metadata.magic = RAID_MAGIC;
    metadata.num_inodes = MAX_RAID_INODES;
    metadata.num_blocks = NUM_RAID_BLOCKS;

    FILE *meta = open_file(path, "wb");
    write_exact(meta, &metadata, sizeof(metadata));
    fclose(meta);
}

static void read_metadata(const char *path, struct raid_metadata *metadata) {
    FILE *meta = open_file(path, "rb");
    read_exact(meta, metadata, sizeof(*metadata));
    fclose(meta);
    if (metadata->magic != RAID_MAGIC) {
        fprintf(stderr, "metadados RAID invalidos\n");
        exit(EXIT_FAILURE);
    }
}

static void write_metadata(const char *path, const struct raid_metadata *metadata) {
    FILE *meta = open_file(path, "rb+");
    write_exact(meta, metadata, sizeof(*metadata));
    fclose(meta);
}

static void write_log(const char *path, int state, int inode_number, int block_id, int size, const char *data) {
    struct transaction_log log_entry;
    memset(&log_entry, 0, sizeof(log_entry));
    log_entry.magic = RAID_MAGIC;
    log_entry.state = state;
    log_entry.inode_number = inode_number;
    log_entry.block_id = block_id;
    log_entry.size = size;
    if (data && size > 0) {
        memcpy(log_entry.data, data, (size_t)size);
    }

    FILE *log = open_file(path, "wb");
    write_exact(log, &log_entry, sizeof(log_entry));
    fclose(log);
}

static int read_log(const char *path, struct transaction_log *log_entry) {
    FILE *log = fopen(path, "rb");
    if (!log) {
        return 0;
    }
    read_exact(log, log_entry, sizeof(*log_entry));
    fclose(log);
    return log_entry->magic == RAID_MAGIC;
}

static void apply_log_to_metadata(const char *meta_path, const struct transaction_log *log_entry) {
    if (log_entry->inode_number < 0 || log_entry->inode_number >= MAX_RAID_INODES ||
        log_entry->block_id < 0 || log_entry->block_id >= NUM_RAID_BLOCKS) {
        return;
    }

    struct raid_metadata metadata;
    read_metadata(meta_path, &metadata);
    metadata.inodes[log_entry->inode_number].used = 1;
    metadata.inodes[log_entry->inode_number].size = log_entry->size;
    metadata.inodes[log_entry->inode_number].logical_block_id = log_entry->block_id;
    write_metadata(meta_path, &metadata);
}

static void recover_transaction_log(const char *disk0, const char *disk1,
                                    const char *meta_path, const char *log_path) {
    struct transaction_log log_entry;
    if (!read_log(log_path, &log_entry)) {
        return;
    }

    if (log_entry.state == LOG_STATE_PENDING) {
        /* Se havia escrita pendente, reaplicamos nos dois discos antes de continuar. */
        write_block(disk0, log_entry.block_id, log_entry.data);
        write_block(disk1, log_entry.block_id, log_entry.data);
        apply_log_to_metadata(meta_path, &log_entry);
        write_log(log_path, LOG_STATE_COMMITTED, log_entry.inode_number,
                  log_entry.block_id, log_entry.size, log_entry.data);
    } else if (log_entry.state == LOG_STATE_COMMITTED) {
        apply_log_to_metadata(meta_path, &log_entry);
    }
}

static void init_raid(const char *disk0, const char *disk1, const char *meta_path, const char *log_path) {
    create_zeroed_disk(disk0);
    create_zeroed_disk(disk1);
    init_metadata(meta_path);
    write_log(log_path, LOG_STATE_EMPTY, -1, -1, 0, NULL);
    printf("raid-1 inicializado com %d blocos de %d bytes por disco\n", NUM_RAID_BLOCKS, BLOCK_SIZE);
}

static int block_in_use(const struct raid_metadata *metadata, int block_id) {
    for (int i = 0; i < metadata->num_inodes; i++) {
        if (metadata->inodes[i].used && metadata->inodes[i].logical_block_id == block_id) {
            return 1;
        }
    }
    return 0;
}

static int allocate_logical_block(const struct raid_metadata *metadata) {
    for (int i = 0; i < metadata->num_blocks; i++) {
        if (!block_in_use(metadata, i)) {
            return i;
        }
    }
    return -1;
}

static void raid1_write(const char *disk0, const char *disk1, const char *meta_path,
                        const char *log_path, int inode_number, const char *text) {
    size_t size = strlen(text);
    if (size > BLOCK_SIZE) {
        fprintf(stderr, "o RAID simples suporta ate %d bytes por inode\n", BLOCK_SIZE);
        exit(EXIT_FAILURE);
    }
    if (inode_number < 0 || inode_number >= MAX_RAID_INODES) {
        fprintf(stderr, "inode fora do intervalo\n");
        exit(EXIT_FAILURE);
    }

    recover_transaction_log(disk0, disk1, meta_path, log_path);

    struct raid_metadata metadata;
    char block[BLOCK_SIZE] = {0};
    read_metadata(meta_path, &metadata);

    int block_id = metadata.inodes[inode_number].used
                       ? metadata.inodes[inode_number].logical_block_id
                       : allocate_logical_block(&metadata);
    if (block_id < 0) {
        fprintf(stderr, "sem blocos logicos livres\n");
        exit(EXIT_FAILURE);
    }

    memcpy(block, text, size);
    /* Write-ahead log: primeiro registra a intencao, depois altera os discos. */
    write_log(log_path, LOG_STATE_PENDING, inode_number, block_id, (int)size, block);
    write_block(disk0, block_id, block);
    write_block(disk1, block_id, block);

    metadata.inodes[inode_number].used = 1;
    metadata.inodes[inode_number].size = (int)size;
    metadata.inodes[inode_number].logical_block_id = block_id;
    write_metadata(meta_path, &metadata);
    /* So depois das duas escritas e dos metadados a transacao vira committed. */
    write_log(log_path, LOG_STATE_COMMITTED, inode_number, block_id, (int)size, block);

    printf("inode %d gravado no bloco logico %d em ambos os discos\n", inode_number, block_id);
}

static void raid1_read(const char *disk0, const char *disk1, const char *meta_path, int inode_number) {
    struct raid_metadata metadata;
    char b0[BLOCK_SIZE + 1] = {0};
    char b1[BLOCK_SIZE + 1] = {0};
    read_metadata(meta_path, &metadata);

    if (inode_number < 0 || inode_number >= metadata.num_inodes ||
        !metadata.inodes[inode_number].used) {
        fprintf(stderr, "inode nao alocado\n");
        exit(EXIT_FAILURE);
    }

    int block_id = metadata.inodes[inode_number].logical_block_id;
    int size = metadata.inodes[inode_number].size;
    read_block(disk0, block_id, b0);
    read_block(disk1, block_id, b1);

    if (memcmp(b0, b1, BLOCK_SIZE) != 0) {
        fprintf(stderr, "aviso: discos divergentes para o inode %d\n", inode_number);
    }

    b0[size] = '\0';
    printf("%s\n", b0);
}

static int repair_from_log(const char *disk0, const char *disk1, const char *log_path,
                           int inode_number, int block_id) {
    struct transaction_log log_entry;

    if (read_log(log_path, &log_entry) &&
        log_entry.inode_number == inode_number &&
        log_entry.block_id == block_id &&
        (log_entry.state == LOG_STATE_PENDING || log_entry.state == LOG_STATE_COMMITTED)) {
        write_block(disk0, block_id, log_entry.data);
        write_block(disk1, block_id, log_entry.data);
        write_log(log_path, LOG_STATE_COMMITTED, log_entry.inode_number,
                  log_entry.block_id, log_entry.size, log_entry.data);
        return 1;
    }

    return 0;
}

static int verify_inode_blocks(const char *disk0, const char *disk1, const char *log_path,
                               int inode_number, const struct raid_inode *node) {
    char b0[BLOCK_SIZE];
    char b1[BLOCK_SIZE];
    int block_id = node->logical_block_id;

    read_block(disk0, block_id, b0);
    read_block(disk1, block_id, b1);

    /* RAID-1 espera que o mesmo bloco logico tenha o mesmo conteudo nos dois discos. */
    if (memcmp(b0, b1, BLOCK_SIZE) == 0) {
        printf("integridade ok: inode %d, bloco logico %d\n", inode_number, block_id);
        return 1;
    }

    if (repair_from_log(disk0, disk1, log_path, inode_number, block_id)) {
        printf("divergencia corrigida usando o log: inode %d, bloco logico %d\n",
               inode_number, block_id);
        return 1;
    }

    fprintf(stderr, "divergencia detectada no inode %d, mas o log nao contem dados para correcao\n",
            inode_number);
    return 0;
}

static void raid1_verify_inode(const char *disk0, const char *disk1, const char *meta_path,
                               const char *log_path, int inode_number) {
    struct raid_metadata metadata;

    recover_transaction_log(disk0, disk1, meta_path, log_path);
    read_metadata(meta_path, &metadata);
    if (inode_number < 0 || inode_number >= metadata.num_inodes ||
        !metadata.inodes[inode_number].used) {
        fprintf(stderr, "inode nao alocado\n");
        exit(EXIT_FAILURE);
    }

    if (!verify_inode_blocks(disk0, disk1, log_path, inode_number,
                             &metadata.inodes[inode_number])) {
        exit(EXIT_FAILURE);
    }
}

static void raid1_verify_all(const char *disk0, const char *disk1,
                             const char *meta_path, const char *log_path) {
    struct raid_metadata metadata;
    int checked = 0;
    int failures = 0;

    recover_transaction_log(disk0, disk1, meta_path, log_path);
    read_metadata(meta_path, &metadata);
    for (int i = 0; i < metadata.num_inodes; i++) {
        if (!metadata.inodes[i].used) {
            continue;
        }
        checked++;
        if (!verify_inode_blocks(disk0, disk1, log_path, i, &metadata.inodes[i])) {
            failures++;
        }
    }

    if (failures > 0) {
        fprintf(stderr, "verificacao concluida com %d falha(s) em %d inode(s)\n",
                failures, checked);
        exit(EXIT_FAILURE);
    }

    printf("verificacao concluida: %d inode(s) alocado(s) verificado(s)\n", checked);
}

static void corrupt_disk(const char *disk_path, int block_id, const char *text) {
    char block[BLOCK_SIZE] = {0};
    size_t size = strlen(text);
    if (size > BLOCK_SIZE) {
        size = BLOCK_SIZE;
    }
    memcpy(block, text, size);
    write_block(disk_path, block_id, block);
    printf("bloco %d corrompido em %s\n", block_id, disk_path);
}

static void usage(const char *program) {
    fprintf(stderr,
            "uso:\n"
            "  %s init <disk0.bin> <disk1.bin> <raid_meta.bin> <raid.log>\n"
            "  %s write <disk0.bin> <disk1.bin> <raid_meta.bin> <raid.log> <inode> <texto>\n"
            "  %s read <disk0.bin> <disk1.bin> <raid_meta.bin> <inode>\n"
            "  %s verify <disk0.bin> <disk1.bin> <raid_meta.bin> <raid.log> [inode]\n"
            "  %s corrupt <disk.bin> <bloco> <texto>\n",
            program, program, program, program, program);
    exit(EXIT_FAILURE);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        usage(argv[0]);
    }

    if (strcmp(argv[1], "init") == 0 && argc == 6) {
        init_raid(argv[2], argv[3], argv[4], argv[5]);
    } else if (strcmp(argv[1], "write") == 0 && argc == 8) {
        raid1_write(argv[2], argv[3], argv[4], argv[5], atoi(argv[6]), argv[7]);
    } else if (strcmp(argv[1], "read") == 0 && argc == 6) {
        raid1_read(argv[2], argv[3], argv[4], atoi(argv[5]));
    } else if (strcmp(argv[1], "verify") == 0 && argc == 6) {
        raid1_verify_all(argv[2], argv[3], argv[4], argv[5]);
    } else if (strcmp(argv[1], "verify") == 0 && argc == 7) {
        raid1_verify_inode(argv[2], argv[3], argv[4], argv[5], atoi(argv[6]));
    } else if (strcmp(argv[1], "corrupt") == 0 && argc == 5) {
        corrupt_disk(argv[2], atoi(argv[3]), argv[4]);
    } else {
        usage(argv[0]);
    }

    return 0;
}
