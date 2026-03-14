// SPDX-License-Identifier: GPL-2.0
/*
 * hugepage_migrate.c
 *
 * Sysfs-driven HugePage NUMA migration driver.
 *
 * Usage:
 *   # Set target physical address (of a hugepage)
 *   echo 0x200000000 > /sys/kernel/hugepage_migrate/phys_addr
 *
 *   # Set target NUMA node
 *   echo 1 > /sys/kernel/hugepage_migrate/target_node
 *
 *   # Trigger migration
 *   echo 1 > /sys/kernel/hugepage_migrate/migrate
 *
 *   # Read last result
 *   cat /sys/kernel/hugepage_migrate/result
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/kobject.h>
#include <linux/sysfs.h>
#include <linux/mm.h>
#include <linux/migrate.h>
#include <linux/hugetlb.h>
#include <linux/nodemask.h>
#include <linux/pfn.h>
#include <linux/page-flags.h>
#include <linux/mmzone.h>
#include <linux/slab.h>
#include <linux/list.h>
#include <linux/cpuset.h>

MODULE_LICENSE("GPL");
MODULE_AUTHOR("hugepage_migrate driver");
MODULE_DESCRIPTION("Migrate hugepage to specified NUMA node via sysfs");
MODULE_VERSION("1.0");

/* ------------------------------------------------------------------ */
/* Driver state                                                         */
/* ------------------------------------------------------------------ */

static struct kobject *hpm_kobj;

static unsigned long hpm_phys_addr  = 0;   /* physical address set by user  */
static int           hpm_target_node = -1; /* NUMA node set by user          */
static char          hpm_result[256] = "not run yet\n";

/* ------------------------------------------------------------------ */
/* Helper: pfn → struct page, with hugepage validation                 */
/* ------------------------------------------------------------------ */

static struct page *phys_to_hugepage(unsigned long phys, char *errbuf,
				     size_t errsz)
{
	unsigned long pfn;
	struct page  *page;

	if (!PAGE_ALIGNED(phys)) {
		snprintf(errbuf, errsz,
			 "error: phys_addr 0x%lx is not page-aligned\n", phys);
		return NULL;
	}

	pfn = phys >> PAGE_SHIFT;

	if (!pfn_valid(pfn)) {
		snprintf(errbuf, errsz,
			 "error: pfn 0x%lx is not valid\n", pfn);
		return NULL;
	}

	page = pfn_to_page(pfn);
	if (!page) {
		snprintf(errbuf, errsz, "error: pfn_to_page returned NULL\n");
		return NULL;
	}

	/*
	 * Accept both traditional hugetlb pages (PageHuge) and
	 * THP compound pages (PageTransHuge).
	 */
	if (!PageHuge(page) && !PageTransHuge(page)) {
		snprintf(errbuf, errsz,
			 "error: page at pfn 0x%lx is neither a hugetlb "
			 "nor a THP page (flags: 0x%lx)\n",
			 pfn, page->flags);
		return NULL;
	}

	/* For compound pages always work with the head page */
	if (PageCompound(page))
		page = compound_head(page);

	return page;
}

/* ------------------------------------------------------------------ */
/* Core migration logic                                                 */
/* ------------------------------------------------------------------ */

static int do_migrate(void)
{
	struct page    *page;
	nodemask_t      nmask;
	char            errbuf[256];
	int             rc;

	/* --- validate inputs --- */
	if (hpm_phys_addr == 0) {
		snprintf(hpm_result, sizeof(hpm_result),
			 "error: phys_addr not set\n");
		return -EINVAL;
	}
	if (hpm_target_node < 0 || hpm_target_node >= MAX_NUMNODES ||
	    !node_online(hpm_target_node)) {
		snprintf(hpm_result, sizeof(hpm_result),
			 "error: target_node %d is invalid or offline\n",
			 hpm_target_node);
		return -EINVAL;
	}

	/* --- resolve physical address → struct page --- */
	page = phys_to_hugepage(hpm_phys_addr, errbuf, sizeof(errbuf));
	if (!page) {
		strncpy(hpm_result, errbuf, sizeof(hpm_result) - 1);
		hpm_result[sizeof(hpm_result) - 1] = '\0';
		return -EINVAL;
	}

	pr_info("hugepage_migrate: migrating page pfn=0x%lx "
		"(currently on node %d) → node %d\n",
		page_to_pfn(page), page_to_nid(page), hpm_target_node);

	/* Already on the target node? */
	if (page_to_nid(page) == hpm_target_node) {
		snprintf(hpm_result, sizeof(hpm_result),
			 "ok: page pfn=0x%lx is already on node %d, "
			 "no migration needed\n",
			 page_to_pfn(page), hpm_target_node);
		return 0;
	}

	/* --- build the node mask and call migrate_pages() --- */
	nodes_clear(nmask);
	node_set(hpm_target_node, nmask);

	/*
	 * migrate_pages() expects a linked list of pages.
	 * We build a temporary list with just our one page.
	 *
	 * MIGRATE_SYNC          – wait for completion
	 * MR_NUMA_MISPLACED     – migration reason
	 */
	{
		LIST_HEAD(pagelist);

		/* get_page / isolate_lru_page are needed before
		 * adding the page to the migration list.               */
		get_page(page);

		rc = isolate_lru_page(page);
		if (rc) {
			put_page(page);
			snprintf(hpm_result, sizeof(hpm_result),
				 "error: isolate_lru_page failed: %d "
				 "(page may be pinned or not on LRU)\n", rc);
			return rc;
		}

		list_add_tail(&page->lru, &pagelist);

		rc = migrate_pages(&pagelist, alloc_migration_target, NULL,
				   (unsigned long)&nmask,
				   MIGRATE_SYNC, MR_NUMA_MISPLACED, NULL);

		/*
		 * migrate_pages() returns the number of pages that were
		 * NOT migrated (0 = all migrated successfully).
		 * Pages remaining in the list must be put back on LRU.
		 */
		if (!list_empty(&pagelist)) {
			putback_movable_pages(&pagelist);
		} else {
			/* page was migrated; balance the get_page above */
			put_page(page);
		}
	}

	if (rc == 0) {
		snprintf(hpm_result, sizeof(hpm_result),
			 "ok: migrated pfn=0x%lx to node %d\n",
			 page_to_pfn(page), hpm_target_node);
		pr_info("hugepage_migrate: migration succeeded\n");
	} else {
		snprintf(hpm_result, sizeof(hpm_result),
			 "error: migrate_pages returned %d "
			 "(%d page(s) not migrated)\n", rc, rc);
		pr_warn("hugepage_migrate: migration failed (rc=%d)\n", rc);
	}

	return (rc == 0) ? 0 : -EIO;
}

/* ------------------------------------------------------------------ */
/* sysfs attributes                                                     */
/* ------------------------------------------------------------------ */

/* --- phys_addr --- */
static ssize_t phys_addr_show(struct kobject *kobj,
			      struct kobj_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "0x%lx\n", hpm_phys_addr);
}

static ssize_t phys_addr_store(struct kobject *kobj,
			       struct kobj_attribute *attr,
			       const char *buf, size_t count)
{
	unsigned long val;
	int rc = kstrtoul(buf, 0, &val);
	if (rc)
		return rc;
	hpm_phys_addr = val;
	pr_info("hugepage_migrate: phys_addr set to 0x%lx\n", hpm_phys_addr);
	return count;
}

static struct kobj_attribute attr_phys_addr =
	__ATTR(phys_addr, 0644, phys_addr_show, phys_addr_store);

/* --- target_node --- */
static ssize_t target_node_show(struct kobject *kobj,
				struct kobj_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%d\n", hpm_target_node);
}

static ssize_t target_node_store(struct kobject *kobj,
				 struct kobj_attribute *attr,
				 const char *buf, size_t count)
{
	int val;
	int rc = kstrtoint(buf, 0, &val);
	if (rc)
		return rc;
	hpm_target_node = val;
	pr_info("hugepage_migrate: target_node set to %d\n", hpm_target_node);
	return count;
}

static struct kobj_attribute attr_target_node =
	__ATTR(target_node, 0644, target_node_show, target_node_store);

/* --- migrate (write-only trigger) --- */
static ssize_t migrate_store(struct kobject *kobj,
			     struct kobj_attribute *attr,
			     const char *buf, size_t count)
{
	int val;
	int rc = kstrtoint(buf, 0, &val);
	if (rc)
		return rc;
	if (val == 1)
		do_migrate();   /* result stored in hpm_result */
	return count;
}

static struct kobj_attribute attr_migrate =
	__ATTR(migrate, 0200, NULL, migrate_store);

/* --- result (read-only) --- */
static ssize_t result_show(struct kobject *kobj,
			   struct kobj_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%s", hpm_result);
}

static struct kobj_attribute attr_result =
	__ATTR(result, 0444, result_show, NULL);

/* attribute group */
static struct attribute *hpm_attrs[] = {
	&attr_phys_addr.attr,
	&attr_target_node.attr,
	&attr_migrate.attr,
	&attr_result.attr,
	NULL,
};

static const struct attribute_group hpm_attr_group = {
	.attrs = hpm_attrs,
};

/* ------------------------------------------------------------------ */
/* Module init / exit                                                   */
/* ------------------------------------------------------------------ */

static int __init hugepage_migrate_init(void)
{
	int rc;

	hpm_kobj = kobject_create_and_add("hugepage_migrate", kernel_kobj);
	if (!hpm_kobj)
		return -ENOMEM;

	rc = sysfs_create_group(hpm_kobj, &hpm_attr_group);
	if (rc) {
		kobject_put(hpm_kobj);
		return rc;
	}

	pr_info("hugepage_migrate: driver loaded. "
		"sysfs: /sys/kernel/hugepage_migrate/\n");
	return 0;
}

static void __exit hugepage_migrate_exit(void)
{
	sysfs_remove_group(hpm_kobj, &hpm_attr_group);
	kobject_put(hpm_kobj);
	pr_info("hugepage_migrate: driver unloaded\n");
}

module_init(hugepage_migrate_init);
module_exit(hugepage_migrate_exit);
