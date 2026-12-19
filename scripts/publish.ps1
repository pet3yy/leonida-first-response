# Sends the last commit to the public GitHub repo, without the private notes (vault) and this PC's paths, and under the
# GitHub account's name, in the whole history. The same commits always become the same public ones, so each run only adds the new ones.
$ErrorActionPreference = 'Stop'
Set-Location "$PSScriptRoot\.."
$env:FILTER_BRANCH_SQUELCH_WARNING = '1'
git diff --quiet HEAD
if ($LASTEXITCODE) { throw 'Commit first' }
git branch -f public HEAD
$who = 'export GIT_AUTHOR_NAME=pet3yy GIT_COMMITTER_NAME=pet3yy GIT_AUTHOR_EMAIL=148925945+pet3yy@users.noreply.github.com GIT_COMMITTER_EMAIL=148925945+pet3yy@users.noreply.github.com'
git filter-branch -f --prune-empty --env-filter $who --index-filter 'git rm -r -q --cached --ignore-unmatch vault scripts/mods-folder.txt' -- public
if ($LASTEXITCODE) { throw 'The public history was not made' }
if (git log public --format=%h -- vault scripts/mods-folder.txt) { throw 'Private files are still in the public history' }
git push origin public:main
