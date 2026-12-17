# GitHub reference

The handful of Git commands this project uses, in the order you need them. Type them in the VS Code terminal (**Terminal > New Terminal**), one line at a time. In the examples, replace `42` with your PR number and `my-change` with your branch name.

## The short version

| I want to... | Type |
|---|---|
| See where I am and what I've changed | `git status` |
| Get the latest main code | `git switch main` then `git pull` |
| Get a PR to test it | `git fetch origin pull/42/head:pr42` then `git switch pr42` |
| Update a PR I already have | `git pull origin pull/42/head` (while on `pr42`) |
| Start my own change | `git switch -c my-change` |
| Save my change | `git add -A` then `git commit -m "What I changed"` |
| Send it to GitHub | `git push -u origin my-change` |
| Throw away my edits to one file | `git restore path/to/file` |

## A few words

- **main**: the good, merged code.
- **Branch**: a separate copy to work on, so `main` stays safe.
- **Commit**: a saved step on your PC, with a message. GitHub doesn't have it until you push.
- **Pull**: GitHub to your PC. **Push**: your PC to GitHub.
- **PR (pull request)**: asking to merge a branch into `main`. The automatic checks run on it.

## Get the latest code

Do this before you start anything, and after every merge:

```
git switch main
git pull
```

## Test a PR before merging

1. On the PR page, check for the **green tick** ([[How Checks Work|How-Checks-Work]]).
2. Run `git status`. If it lists changed files, deal with them first ([see below](#git-wont-let-me-switch-branches)).
3. Get the PR and switch to it:

   ```
   git fetch origin pull/42/head:pr42
   git switch pr42
   ```

4. Build and try it: in the simulator ([[Testing in Wokwi|Testing-in-Wokwi]]) or on a board that has passed its self-test ([[Building and Flashing|Building-and-Flashing]]). The PR description says what to look for.
5. **If the PR is updated** while you're testing, stay on `pr42`, get the new commits, then build again:

   ```
   git pull origin pull/42/head
   ```

6. Go back to main when you're done: `git switch main`

## Merge a PR

Merging happens on the GitHub website:

1. Open the PR. Check that the tick is green and that your test worked.
2. Click **Merge pull request**, then **Confirm merge**.
3. Click **Delete branch** if GitHub offers it. The work is safe in `main`.
4. On your PC, get the merged code and remove your test copy:

   ```
   git switch main
   git pull
   git branch -D pr42
   ```

`-D` deletes the branch from your PC even if it has commits that aren't in `main`, so only use it on test copies.

## Make your own change

1. Start a branch from the latest main:

   ```
   git switch main
   git pull
   git switch -c my-change
   ```

2. Edit and save your files, then look at what changed:

   ```
   git status
   git diff
   ```

   Press **q** to leave a long `git diff`. If you flashed a board in live mode, make sure `kCanSelfTestLoopback` is back to `true`.

3. Commit. `git add -A` takes every changed file; to take just one, use `git add path/to/file`.

   ```
   git add -A
   git commit -m "Fix the oil pressure label"
   ```

4. Push:

   ```
   git push -u origin my-change
   ```

   After the first time on a branch, plain `git push` is enough.

5. Open the PR: go to [the repository](https://github.com/pilkeja/ESP32Porsche914), click **Compare & pull request**, say what changed and how to test it, then click **Create pull request**.

To add more to the same PR, commit and `git push` again. The PR updates and the checks run again by themselves.

Commit on a branch, not on `main`. A change pushed straight to `main` skips the PR, so nothing is checked until it's already in.

## Add a commit to someone else's PR

`pr42` is only for testing. To add to a PR (one Claude opened, for example), use its real branch name, shown under the PR title:

```
git fetch
git switch claude/the-branch-name
git pull
```

Then edit, commit and `git push`.

## When something goes wrong

### Git won't let me switch branches

"Your local changes would be overwritten" means you have edits that aren't committed. Either put them aside:

```
git stash
```

and bring them back later, on the branch where you want them, with `git stash pop`. Or, if you don't need them, throw them away one file at a time. **This can't be undone:**

```
git restore path/to/file
```

### Other problems

| What you see | What to do |
|---|---|
| I committed to `main` by mistake, and haven't pushed | `git switch -c my-change`, then push that branch and open a PR. Then run `git switch main` and tell Claude, who can tidy up `main` |
| "Updates were rejected" when pushing | GitHub has commits you don't. Run `git pull`, then `git push` |
| "Not possible to fast-forward", "divergent" or "conflict" when updating a `pr42` test copy | The PR was rewritten. Run `git merge --abort` (an error here is fine), `git switch main`, `git branch -D pr42`, then get the PR again |
| "CONFLICT" when pulling your own branch | Two changes touched the same lines. `git merge --abort` puts things back as they were; then ask Claude for help |
| The terminal fills with text and stops at `:` | Press **q** |
| An editor opens asking for a merge message | In VS Code, close the tab. In the terminal, type `:wq` and press Enter |
| The build fails after switching branches | Click the bin (Clean) in VS Code, then build again |

## The same thing with buttons

VS Code's **Source Control** panel (the branch icon on the left) covers the everyday steps: **+** next to a file is `git add`, the message box and **Commit** are `git commit`, and **Sync Changes** is a pull and a push together. The branch name at the bottom left switches branches. Getting a PR by its number is easiest in the terminal.

How PRs, labels and milestones are used here is on [[How We Work|How-We-Work]].
