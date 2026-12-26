/* 用可控的分配失败检查节点所有权和后序释放。 */
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>

static int failAllocation, liveBlocks;

static void *testMalloc(size_t bytes) {
    void *p = failAllocation ? NULL : malloc(bytes);
    if (p) liveBlocks++;
    return p;
}

static void *testRealloc(void *old, size_t bytes) {
    int newBlock = old == NULL;
    void *p = failAllocation ? NULL : realloc(old, bytes);
    if (p && newBlock) liveBlocks++;
    return p;
}

static void testFree(void *p) {
    if (p) liveBlocks--;
    free(p);
}

#define malloc testMalloc
#define realloc testRealloc
#define free testFree
#define main commentProgramMain
#include "../comments/comment_system.c"
#undef main
#undef malloc
#undef realloc
#undef free

int main(void) {
    CommentSystem s;
    initCommentSystem(&s);
    failAllocation = 1;
    assert(!createCommentNode(1, "test", "A"));
    failAllocation = 0;
    for (int i = 1; i <= INIT_CHILDREN_CAPACITY; i++) {
        CommentNode *node = createCommentNode(i, "root", "A");
        assert(node && addRootComment(&s, node));
    }
    CommentNode *parent = s.rootComments[0];
    CommentNode *reply = createCommentNode(5, "reply", "B");
    CommentNode **before = s.rootComments;
    failAllocation = 1;
    assert(!addRootComment(&s, reply));
    assert(s.rootComments == before && s.rootCount == 4);
    assert(!addReply(parent, reply));
    assert(!reply->parent && !parent->children && parent->childCount == 0);
    failAllocation = 0;
    assert(addReply(parent, reply));
    for (int i = 6; i <= 8; i++)
        assert(addReply(parent, createCommentNode(i, "reply", "B")));
    CommentNode *extra = createCommentNode(9, "extra", "C");
    before = parent->children;
    failAllocation = 1;
    assert(!addReply(parent, extra));
    assert(parent->children == before && parent->childCount == 4);
    failAllocation = 0;
    assert(addReply(reply, extra));
    assert(addReply(extra, createCommentNode(10, "third", "D")));
    CommentNode *fourth = createCommentNode(11, "fourth", "E");
    assert(!addReply(extra->children[0], fourth));
    deleteComment(fourth);
    assert(countTotalComments(&s) == 10);
    assert(deleteCommentFromSystem(&s, 5));
    assert(countTotalComments(&s) == 7 && parent->childCount == 3);
    clearSystem(&s);
    assert(liveBlocks == 0);
    puts("Allocation failure tests passed. Live blocks: 0");
    return 0;
}
