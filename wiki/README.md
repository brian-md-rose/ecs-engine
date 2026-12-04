# Wiki source

These pages are the source of the GitHub wiki. To publish: create the first wiki page once in the GitHub UI (Wiki tab, "Create the first page"), then:

```bash
git clone https://github.com/brian-md-rose/ecs-engine.wiki.git
cp wiki/*.md ecs-engine.wiki/   # then delete README.md from the copy
cd ecs-engine.wiki && git add -A && git commit -m "Add wiki pages" && git push
```
