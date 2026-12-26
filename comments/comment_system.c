#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <limits.h>
#include <errno.h>

#define MAX_CONTENT_LEN 512
#define MAX_AUTHOR_LEN 64
#define MAX_DEPTH 3
#define INIT_CHILDREN_CAPACITY 4
#define DATA_FILE "comments.txt"

typedef struct CommentNode {
    int id;
    char content[MAX_CONTENT_LEN];
    char author[MAX_AUTHOR_LEN];
    time_t timestamp;
    int likeCount;
    struct CommentNode *parent;
    struct CommentNode **children;
    int childCount, childCapacity;
    int depth;  /* 主评论为 0，回复为 1 到 3 */
} CommentNode;

typedef struct {
    CommentNode **rootComments;
    int rootCount, rootCapacity;
    int nextId;
} CommentSystem;

void initCommentSystem(CommentSystem *system) {
    if (!system) return;
    system->rootComments = NULL;
    system->rootCount = system->rootCapacity = 0;
    system->nextId = 1;
}

static int validText(const char *s, size_t limit) {
    return s && strlen(s) < limit && s[strspn(s, " \t")] != '\0'
           && !strpbrk(s, "\r\n");
}

CommentNode *createCommentNode(int id, const char *content, const char *author) {
    if (id <= 0 || !validText(content, MAX_CONTENT_LEN) ||
        !validText(author, MAX_AUTHOR_LEN)) return NULL;

    CommentNode *node = malloc(sizeof *node);
    if (!node) return NULL;
    node->id = id;
    strcpy(node->content, content);
    strcpy(node->author, author);
    node->timestamp = time(NULL);
    node->likeCount = 0;
    node->parent = NULL;
    node->children = NULL;
    node->childCount = node->childCapacity = node->depth = 0;
    return node;
}

/* 主评论数组和回复数组共用扩容逻辑。失败时不修改原指针。 */
static int appendNode(CommentNode ***items, int *count, int *capacity, CommentNode *node) {
    if (*count == *capacity) {
        if (*capacity > INT_MAX / 2) return 0;
        int size = *capacity ? *capacity * 2 : INIT_CHILDREN_CAPACITY;
        if ((size_t)size > (size_t)-1 / sizeof **items) return 0;
        CommentNode **larger = realloc(*items, (size_t)size * sizeof *larger);
        if (!larger) return 0;
        *items = larger;
        *capacity = size;
    }
    (*items)[(*count)++] = node;
    return 1;
}

int addRootComment(CommentSystem *system, CommentNode *comment) {
    if (!system || !comment || comment->parent) return 0;
    return appendNode(&system->rootComments, &system->rootCount,
                      &system->rootCapacity, comment);
}

int addReply(CommentNode *parent, CommentNode *reply) {
    if (!parent || !reply || parent == reply || reply->parent || reply->childCount ||
        parent->depth >= MAX_DEPTH) return 0;
    if (!appendNode(&parent->children, &parent->childCount,
                    &parent->childCapacity, reply)) return 0;
    reply->parent = parent;
    reply->depth = parent->depth + 1;
    return 1;
}

static void printComment(const CommentNode *node) {
    char date[32] = "----";
    struct tm *local = localtime(&node->timestamp);
    if (local) strftime(date, sizeof date, "%Y-%m-%d %H:%M:%S", local);
    printf("[%s] %s (点赞: %d, ID: %d)  %s\n", node->author, node->content,
           node->likeCount, node->id, date);
}

/* 前序遍历先显示父评论，再按层级缩进显示每条回复。 */
void displayComment(CommentNode *node, int indent) {
    int i;
    if (!node) return;
    for (i = 0; i < indent; i++) printf("  ");
    printComment(node);
    for (i = 0; i < node->childCount; i++)
        displayComment(node->children[i], indent + 1);
}

void displayAllComments(CommentSystem *system) {
    int i;
    if (!system || system->rootCount == 0) {
        puts("暂无评论！");
        return;
    }
    puts("\n========== 评论列表 ==========");
    for (i = 0; i < system->rootCount; i++) {
        printf("\n--- 主评论 %d ---\n", i + 1);
        displayComment(system->rootComments[i], 0);
    }
}

void postOrderTraverse(CommentNode *node, void (*visit)(CommentNode *)) {
    int i;
    if (!node || !visit) return;
    for (i = 0; i < node->childCount; i++)
        postOrderTraverse(node->children[i], visit);
    visit(node);
}

CommentNode *findCommentById(CommentNode *root, int id) {
    int i;
    if (!root || id <= 0) return NULL;
    if (root->id == id) return root;
    for (i = 0; i < root->childCount; i++) {
        CommentNode *found = findCommentById(root->children[i], id);
        if (found) return found;
    }
    return NULL;
}

CommentNode *findCommentInSystem(CommentSystem *system, int id) {
    int i;
    if (!system || id <= 0) return NULL;
    for (i = 0; i < system->rootCount; i++) {
        CommentNode *found = findCommentById(system->rootComments[i], id);
        if (found) return found;
    }
    return NULL;
}

void findCommentsByAuthor(CommentNode *root, const char *author,
                          CommentNode **results, int *count, int maxResults) {
    int i;
    if (!root || !author || !results || !count || *count < 0 || *count >= maxResults)
        return;
    if (strcmp(root->author, author) == 0) results[(*count)++] = root;
    for (i = 0; i < root->childCount; i++)
        findCommentsByAuthor(root->children[i], author, results, count, maxResults);
}

/* 删除前先摘掉指针，保留其他同级评论的顺序。 */
static void removeNode(CommentNode **items, int *count, CommentNode *node) {
    int i;
    for (i = 0; i < *count && items[i] != node; i++) {}
    if (i == *count) return;
    for (; i + 1 < *count; i++) items[i] = items[i + 1];
    items[--(*count)] = NULL;
}

void removeFromParent(CommentNode *parent, CommentNode *child) {
    if (!parent || !child || child->parent != parent) return;
    removeNode(parent->children, &parent->childCount, child);
    child->parent = NULL;
}

static void freeNode(CommentNode *node) {
    free(node->children);
    free(node);
}

void deleteComment(CommentNode *node) {
    postOrderTraverse(node, freeNode);
}

int deleteCommentFromSystem(CommentSystem *system, int id) {
    CommentNode *node = findCommentInSystem(system, id);
    if (!node) return 0;
    if (node->parent) removeFromParent(node->parent, node);
    else removeNode(system->rootComments, &system->rootCount, node);
    deleteComment(node);
    return 1;
}

void clearSystem(CommentSystem *system) {
    int i;
    if (!system) return;
    for (i = 0; i < system->rootCount; i++) deleteComment(system->rootComments[i]);
    free(system->rootComments);
    initCommentSystem(system);
}

int countAllComments(CommentNode *root) {
    int i, total = 1;
    if (!root) return 0;
    for (i = 0; i < root->childCount; i++) total += countAllComments(root->children[i]);
    return total;
}

int countTotalComments(CommentSystem *system) {
    int i, total = 0;
    if (!system) return 0;
    for (i = 0; i < system->rootCount; i++) total += countAllComments(system->rootComments[i]);
    return total;
}

/* 树高按节点层数计算，单独一个主评论的树高为 1。 */
int getTreeDepth(CommentNode *root) {
    int i, maxDepth = 0;
    if (!root) return 0;
    for (i = 0; i < root->childCount; i++) {
        int depth = getTreeDepth(root->children[i]);
        if (depth > maxDepth) maxDepth = depth;
    }
    return maxDepth + 1;
}

void likeComment(CommentNode *comment) {
    if (!comment) return;
    if (comment->likeCount == INT_MAX) {
        puts("点赞数已达上限。");
        return;
    }
    comment->likeCount++;
    printf("评论 %d 点赞成功！当前点赞数：%d\n", comment->id, comment->likeCount);
}

static void showStats(CommentSystem *system) {
    int i, height = 0;
    int roots = system->rootCount;
    int total = countTotalComments(system);
    for (i = 0; i < roots; i++) {
        int h = getTreeDepth(system->rootComments[i]);
        if (h > height) height = h;
    }
    printf("\n主评论数量：%d\n总评论数量：%d\n", roots, total);
    printf("平均每主评论回复数：%.2f\n", roots ? (double)(total - roots) / roots : 0.0);
    printf("最大回复深度：%d\n", height ? height - 1 : 0);
}

// 扩展功能只在同一组兄弟节点内排序，父子关系保持不变。
static int byTime(const void *a, const void *b) {
    const CommentNode *x = *(CommentNode *const *)a;
    const CommentNode *y = *(CommentNode *const *)b;
    if (x->timestamp != y->timestamp) return x->timestamp > y->timestamp ? -1 : 1;
    return y->id - x->id;
}

static int byLikes(const void *a, const void *b) {
    const CommentNode *x = *(CommentNode *const *)a;
    const CommentNode *y = *(CommentNode *const *)b;
    if (x->likeCount != y->likeCount) return y->likeCount - x->likeCount;
    return byTime(a, b);
}

static void sortGroup(CommentNode **items, int count, int (*compare)(const void *, const void *)) {
    int i;
    if (count > 1) qsort(items, (size_t)count, sizeof *items, compare);
    for (i = 0; i < count; i++)
        sortGroup(items[i]->children, items[i]->childCount, compare);
}

static void drawTree(CommentNode *node, const char *prefix, int last) {
    int i;
    char next[4 * (MAX_DEPTH + 1) + 1];
    printf("%s%s", prefix, last ? "`-- " : "|-- ");
    printComment(node);
    strcpy(next, prefix);
    strcat(next, last ? "    " : "|   ");
    for (i = 0; i < node->childCount; i++)
        drawTree(node->children[i], next, i == node->childCount - 1);
}

/* 返回 1 表示成功，0 表示输入结束，-1 表示一行过长或含有空字节。 */
static int readLine(FILE *stream, char *text, int capacity) {
    int c, n = 0, invalid = 0;
    while ((c = fgetc(stream)) != EOF && c != '\n') {
        if (n >= capacity - 1 || c == '\0') invalid = 1;
        else text[n++] = (char)c;
    }
    if (invalid) return -1;
    if (c == EOF && n == 0) return 0;
    if (n > 0 && text[n - 1] == '\r') n--;
    text[n] = '\0';
    return 1;
}

static int parseNumber(const char *line, long long max, long long *out) {
    char *end;
    errno = 0;
    long long value = strtoll(line, &end, 10);
    if (errno || end == line || end[strspn(end, " \t")] || value < 0 || value > max)
        return 0;
    *out = value;
    return 1;
}

/* 按前序保存深度、ID、点赞数、时间戳、作者、正文，每项各占一行。 */
static int writeTree(FILE *file, CommentNode *node) {
    int i;
    if (fprintf(file, "%d\n%d\n%d\n%lld\n%s\n%s\n", node->depth, node->id,
                node->likeCount, (long long)node->timestamp, node->author, node->content) < 0)
        return 0;
    for (i = 0; i < node->childCount; i++)
        if (!writeTree(file, node->children[i])) return 0;
    return 1;
}

static int saveComments(CommentSystem *system) {
    int i;
    FILE *file = fopen(DATA_FILE ".tmp", "w");
    if (!file) return 0;
    int ok = fprintf(file, "COMMENTS-1\n%d\n%d\n", system->nextId,
                     countTotalComments(system)) > 0;
    for (i = 0; ok && i < system->rootCount; i++)
        ok = writeTree(file, system->rootComments[i]);
    if (fclose(file) != 0) ok = 0;
    if (!ok) return 0;

    /* Windows 的 rename 不覆盖现有文件，替换前先保留上一份存档。 */
    if (rename(DATA_FILE ".tmp", DATA_FILE) == 0) return 1;
    if (errno != EEXIST) return 0;
    if (remove(DATA_FILE ".bak") != 0 && errno != ENOENT) return 0;
    if (rename(DATA_FILE, DATA_FILE ".bak") != 0) return 0;
    if (rename(DATA_FILE ".tmp", DATA_FILE) == 0) return 1;
    rename(DATA_FILE ".bak", DATA_FILE);
    return 0;
}

static int readNumber(FILE *file, long long max, long long *number) {
    char line[32];
    return readLine(file, line, sizeof line) == 1 && parseNumber(line, max, number);
}

static int readForest(FILE *file, CommentSystem *temp) {
    char line[32], content[MAX_CONTENT_LEN], author[MAX_AUTHOR_LEN];
    long long nextId, total, depth, id, likes, stamp;
    CommentNode *path[MAX_DEPTH + 1];
    int i, previous = -1;
    if (readLine(file, line, sizeof line) != 1 || strcmp(line, "COMMENTS-1") ||
        !readNumber(file, INT_MAX, &nextId) || nextId < 1 ||
        !readNumber(file, nextId - 1, &total)) return 0;

    for (i = 0; i < total; i++) {
        if (!readNumber(file, MAX_DEPTH, &depth) || depth > previous + 1 ||
            !readNumber(file, nextId - 1, &id) || id < 1 ||
            findCommentInSystem(temp, (int)id) ||
            !readNumber(file, INT_MAX, &likes) ||
            !readNumber(file, LLONG_MAX, &stamp) || (long long)(time_t)stamp != stamp ||
            readLine(file, author, sizeof author) != 1 ||
            readLine(file, content, sizeof content) != 1) return 0;
        CommentNode *node = createCommentNode((int)id, content, author);
        if (!node) return 0;
        node->timestamp = (time_t)stamp;
        node->likeCount = (int)likes;
        /* 前序中最近访问的上一层节点就是父评论。 */
        if (!(depth == 0 ? addRootComment(temp, node) : addReply(path[depth - 1], node))) {
            deleteComment(node);
            return 0;
        }
        path[depth] = node;
        previous = (int)depth;
    }
    temp->nextId = (int)nextId;
    return fgetc(file) == EOF && !ferror(file);
}

static int loadComments(CommentSystem *system) {
    FILE *file = fopen(DATA_FILE, "r");
    if (!file) return 0;
    CommentSystem temp;
    initCommentSystem(&temp);
    int ok = readForest(file, &temp);
    if (fclose(file) != 0) ok = 0;
    if (!ok) {
        clearSystem(&temp);
        return 0;
    }
    clearSystem(system);
    *system = temp;
    return 1;
}

// 终端输入与菜单
static int inputText(const char *prompt, char *text, int capacity) {
    while (1) {
        printf("%s", prompt);
        fflush(stdout);
        int status = readLine(stdin, text, capacity);
        if (status == 0) return 0;
        if (status == 1 && validText(text, (size_t)capacity)) return 1;
        printf("输入不能为空或超过 %d 字节，请重新输入。\n", capacity - 1);
    }
}

int inputCommentInfo(char *content, char *author) {
    return content && author &&
           inputText("请输入评论内容：", content, MAX_CONTENT_LEN) &&
           inputText("请输入作者名称：", author, MAX_AUTHOR_LEN);
}

static int inputNumber(const char *prompt, int min, int max) {
    char line[32];
    long long value;
    while (inputText(prompt, line, sizeof line)) {
        if (parseNumber(line, max, &value) && value >= min) return (int)value;
        printf("请输入 %d 到 %d 之间的整数。\n", min, max);
    }
    return 0;  /* 结束输入时返回菜单，最终退出并释放内存 */
}

void showMainMenu(void) {
    puts("\n========== 评论系统 ==========");
    puts("1. 添加主评论\n2. 添加回复\n3. 显示所有评论\n4. 查找评论");
    puts("5. 删除评论\n6. 点赞评论\n7. 统计信息\n8. 扩展功能\n0. 退出程序");
}

void showSearchMenu(void) {
    puts("\n========== 查找评论 ==========");
    puts("1. 根据ID查找\n2. 根据作者查找\n0. 返回主菜单");
}

static CommentNode *inputTarget(CommentSystem *system, const char *prompt) {
    int id = inputNumber(prompt, 1, INT_MAX);
    CommentNode *target = findCommentInSystem(system, id);
    if (id && !target) printf("未找到ID为 %d 的评论！\n", id);
    return target;
}

static void publishComment(CommentSystem *system, CommentNode *parent) {
    char content[MAX_CONTENT_LEN], author[MAX_AUTHOR_LEN];
    if (parent && parent->depth >= MAX_DEPTH) {
        printf("超过最大嵌套深度（%d层），无法添加回复。\n", MAX_DEPTH);
        return;
    }
    if (system->nextId == INT_MAX) {
        puts("评论ID已用完。");
        return;
    }
    if (!inputCommentInfo(content, author)) return;
    CommentNode *node = createCommentNode(system->nextId, content, author);
    if (!node || !(parent ? addReply(parent, node) : addRootComment(system, node))) {
        deleteComment(node);
        puts("内存分配失败，评论未发布。");
        return;
    }
    system->nextId++;
    printf("%s添加成功！ID: %d\n", parent ? "回复" : "主评论", node->id);
}

static void searchByAuthor(CommentSystem *system) {
    char author[MAX_AUTHOR_LEN];
    int i, count = 0, total = countTotalComments(system);
    if (!inputText("请输入作者名称：", author, sizeof author)) return;
    CommentNode **results = total ? malloc((size_t)total * sizeof *results) : NULL;
    if (total && !results) {
        puts("内存分配失败，无法查询。");
        return;
    }
    for (i = 0; i < system->rootCount; i++)
        findCommentsByAuthor(system->rootComments[i], author, results, &count, total);
    printf("%s 的评论（共 %d 条）\n", author, count);
    /* 只输出匹配节点，避免把别人的回复也列在这位作者名下。 */
    for (i = 0; i < count; i++) printComment(results[i]);
    free(results);
}

static void searchMenu(CommentSystem *system) {
    while (1) {
        showSearchMenu();
        int choice = inputNumber("请选择操作：", 0, 2);
        if (choice == 0) return;
        if (choice == 1) {
            CommentNode *found = inputTarget(system, "请输入评论ID：");
            if (found) displayComment(found, 0);
        } else searchByAuthor(system);
    }
}

static void extraMenu(CommentSystem *system) {
    int i;
    while (1) {
        puts("\n========== 扩展功能 ==========");
        puts("1. 按点赞数降序排列\n2. 按时间从新到旧排列\n3. 保存到 " DATA_FILE);
        puts("4. 从 " DATA_FILE " 加载（替换当前评论）\n5. 显示分支图\n0. 返回主菜单");
        int choice = inputNumber("请选择操作：", 0, 5);
        switch (choice) {
            case 0: return;
            case 1:
            case 2:
                sortGroup(system->rootComments, system->rootCount, choice == 1 ? byLikes : byTime);
                displayAllComments(system);
                break;
            case 3:
                puts(saveComments(system) ? "保存成功。" : "保存失败，请检查目录权限和磁盘空间。");
                break;
            case 4:
                puts(loadComments(system) ? "加载成功。" : "加载失败，当前评论保持不变。");
                break;
            case 5:
                if (!system->rootCount) puts("暂无评论！");
                for (i = 0; i < system->rootCount; i++)
                    drawTree(system->rootComments[i], "", i == system->rootCount - 1);
                break;
        }
    }
}

int main(void) {
    CommentSystem system;
    initCommentSystem(&system);
    puts("欢迎使用评论系统！");
    while (1) {
        showMainMenu();
        int choice = inputNumber("请选择操作：", 0, 8);
        if (!choice) break;
        switch (choice) {
            case 1:
                publishComment(&system, NULL);
                break;
            case 2: {
                CommentNode *parent = inputTarget(&system, "请输入父评论ID：");
                if (parent) publishComment(&system, parent);
                break;
            }
            case 3:
                displayAllComments(&system);
                break;
            case 4:
                searchMenu(&system);
                break;
            case 5: {
                int id = inputNumber("请输入要删除的评论ID：", 1, INT_MAX);
                if (!id) break;
                if (deleteCommentFromSystem(&system, id))
                    printf("评论 %d 及其所有回复已删除！\n", id);
                else printf("未找到ID为 %d 的评论！\n", id);
                break;
            }
            case 6:
                likeComment(inputTarget(&system, "请输入要点赞的评论ID："));
                break;
            case 7:
                showStats(&system);
                break;
            case 8:
                extraMenu(&system);
                break;
        }
    }
    clearSystem(&system);
    puts("感谢使用，再见！");
    return 0;
}
