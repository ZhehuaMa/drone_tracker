# drone_tracker repository instructions

Before development or builds, read [AGENTS.local.md](AGENTS.local.md) if present.

## Branches

- Develop on `rk3576` unless the task selects another branch. Investigate behavior differences with `git show jetson:<path>` or a branch diff.

## OpenSpec workflow for code changes

Follow these steps in order whenever you write or modify code, in the main worktree or a linked Git worktree. Apply the stage transitions and confirmation rules below when a skill's defaults differ.

1. **Explore.** Use `openspec-explore` before editing code. Review the behavior defined in [main specs](openspec/specs/) and identify what each unarchived [change](openspec/changes/) covers. List its delta specs, which describe changes to the main specs. For each delta requirement, check the main spec for synchronization and the source for a corresponding implementation.
2. **Select the change.** Select the change the user explicitly names. Otherwise, reuse an active change with unfinished implementation if its requirements and design already cover the task. This includes changes whose implementation has yet to start. If the selected plan is complete and applies as written, skip `openspec-update-change` and `openspec-propose` and proceed to step 3. Use `openspec-update-change` without separate confirmation when the selected or closely related active change needs revisions. Use `openspec-propose` when the task has little or no connection to any active change. Before editing code, ensure the proposal, design, delta specs, and `tasks.md` are complete and reflect the requested work.
3. **Implement.** Once planning is complete, continue the same code task with `openspec-apply-change` on the selected change.
4. **Verify and fix.** Use `openspec-verify-fix-loop` on the same change. Check the implementation against all planning artifacts and repeat verification after fixes until no CRITICAL or WARNING findings remain.
5. **Sync and commit.** Use `openspec-sync-specs` to merge the verified delta specs into the main specs. Stage only files from the current task with `git add`. Use `git-commit-message` to write the commit message and commit without a separate confirmation.
6. **Leave the change active.** Reserve `openspec-archive-change` for an explicit user request to archive the change.

Decide whether to split and delegate work, favoring a fresh sub-agent for each loosely related subtask that needs no context from other work and supplies none to later steps, and keeping closely related or context-dependent steps with the same agent.

## Change review

- Read the [RK3576 architecture guide](docs/architecture/RK3576_REFACTORING_PLAN.md) before changing platform boundaries. Check that each build discovers only its own hardware SDKs.
- For changes to asynchronous detection, queues, frame read views, or device buffers, document which thread or device owns and uses each resource. Run the relevant concurrency, stress, or replay checks and review cleanup after partial initialization.
- Update all affected [parameter templates](parameters/README.md) and [launch overrides](launch/) when a default or unit changes.
- Treat bundled dependencies such as `readerwriterqueue.h` and `threadpool.h` as third-party code. Keep edits to them within explicit task scope. Require an explicit request before adding large model binaries to Git.

## Validation evidence

- Report the source revision, actual platform, relevant model and input identities, commands, and exit statuses. Name any checks skipped because hardware, SDKs, models, or recordings were unavailable.
- For production board validation, record the board identity, OS, kernel, toolchain, memory, storage, and device topology. Recheck deployment state and relevant NPU and display device permissions on the selected board. Follow the [deployment guide](deployment/README.md).
- Resolve the board's system `librknnrt.so` path. Compare its version and SHA-256 checksum with the baseline pinned in the [RK3576 SDK image recipe](dockerfiles/Dockerfile.rk3576-humble-amd64) and record the results. Check the shared library version independently of the `rknn_server` service.
