
cat:
	cat /proc/sys/vm/nr_hugepages
prep:
	echo 128 | sudo tee -a /proc/sys/vm/nr_hugepages
