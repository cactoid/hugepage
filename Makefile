
cat:
	cat /proc/sys/vm/nr_hugepages
prep:
	echo 128 | sudo tee -a /proc/sys/vm/nr_hugepages

build:
	gcc mmap_hugepage.c -o mmap_hugepage

clean:
	rm *~
	rm -f mmap_hugepage
