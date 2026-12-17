# Copr's make_srpm build method calls this: make -f .copr/Makefile srpm outdir=<dir> spec=<spec>.
# The SRPM step has network access, the build itself doesn't, so the crates are vendored here.
name := lunebar
version := $(shell sed -n 's/^Version:[[:space:]]*//p' $(spec))
# Monotonic across rebuilds: commit count, then the commit.
snapshot := $(shell git rev-list --count HEAD).git$(shell git rev-parse --short HEAD)

srpm:
	dnf -y install cargo git rpm-build
	git archive --prefix=$(name)-$(version)/ -o $(outdir)/$(name)-$(version).tar.gz HEAD
	cargo vendor --locked $(outdir)/vendor
	tar -C $(outdir) -czf $(outdir)/$(name)-$(version)-vendor.tar.gz vendor
	rpmbuild -bs $(spec) --define '_sourcedir $(outdir)' --define '_srcrpmdir $(outdir)' \
		--define 'snapshot $(snapshot)'
