#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

// 一般的な x86_64 環境の Hugepage サイズは 2MB
#define HUGEPAGE_SIZE (2 * 1024 * 1024)

int main() {
    void *ptr;

    // 1. mmap で Hugepage を割り当てる
    // MAP_HUGETLB フラグが重要。匿名マッピング (MAP_ANONYMOUS) として確保
    ptr = mmap(NULL, HUGEPAGE_SIZE, PROT_READ | PROT_WRITE,
               MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB, -1, 0);

    if (ptr == MAP_FAILED) {
        perror("mmap");
        printf("ヒント: sudo sysctl -w vm.nr_hugepages=10 などで確保されているか確認してください。\n");
        return 1;
    }

    printf("Hugepage を %p に割り当てました。\n", ptr);

    // 2. 書き込み (Write)
    char *message = "Hello, Hugepage!";
    strcpy((char *)ptr, message);
    printf("書き込んだ内容: %s\n", (char *)ptr);

    // 3. 読み込み (Read) 確認
    if (strcmp((char *)ptr, message) == 0) {
        printf("読み書きテスト成功！\n");
    }

    while (1)
      ;

    // 4. 解放
    if (munmap(ptr, HUGEPAGE_SIZE) == -1) {
        perror("munmap");
        return 1;
    }

    printf("Hugepage を解放しました。\n");
    return 0;
}
